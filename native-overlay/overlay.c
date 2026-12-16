// Mathboard Overlay, native: draw over the whole screen on computers without a GPU.
//
// Two windows. The board covers the screen, always on top, and holds the ink; everything on it is
// drawn on the CPU into one shared-memory image, and each frame only the rectangle that changed is
// redrawn and sent to the X server, so a frame costs about the same however big the screen is. The
// menu is a small window of its own above it: it can be dragged and thrown, and it stays (folded to
// its pens) while drawing is off and the board is hidden. The ink comes from ink.c, a port of
// Mathboard's ink.js, so strokes look the same as in Mathboard; the animations follow Mathboard's too.
//
//   mathboard-overlay            start (or, if it's running, nothing)
//   mathboard-overlay --toggle   turn drawing on or off in the running one (for a keyboard shortcut)
//   mathboard-overlay --bench    draw test strokes, print how long frames took, and quit
#include "icons.h"
#include "ink.h"
#include "shapes.h"
#include "text.h"
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <time.h>

// ---- Pens (as in Mathboard's PEN_DEFAULTS) ----

#define HIGHLIGHT_ALPHA 89 // 0.35 of 255
#define ERASER_RADIUS 8 // the default; the eraser's size can be set from 3 to 40
#define DOT_SPACING 100
#define DOT_RADIUS 3.5f
#define PAPER 0xffffffu
#define DOT 0xddddddu

// The stabiliser (app.js: pull, reel, stringLength, emit, catchUpPlan).
#define REST_MS 80
#define REEL_PER_FRAME 0.2
#define SPEED_WINDOW_MS 40
#define CURSOR_HISTORY 400
#define TURN_SPAN_PER_PX 1.5
#define MIN_TURN_SPAN 14
#define TURN_IGNORE 0.25
#define TURN_FULL 0.7
#define MIN_STRING 0.1
#define STRING_GROW 0.25
#define STRING_SHRINK 1
#define FINISH_MS 90 // a stroke's end catches up with the pointer over this
#define FRAME_MS 8   // timed work (animations, reeling, the hold ring) at most this often: 125 times a second

// Shape snapping (app.js: SNAP_*, HOLD_RING_DELAY): hold still at the end of a stroke and it becomes a shape.
#define SNAP_HOLD_MS 550     // this still
#define SNAP_STILL_PX 6      // moving less than this is still
#define SNAP_MAX_LENGTH 5000 // longer strokes are writing, not shapes
#define SNAP_CANCEL_PX 10    // moving this far from where it snapped undoes it (a line or arrow follows instead)
#define HOLD_RING_DELAY 0.3  // the ring that fills while holding shows after this much of the hold

enum { MARKER, NIB, HIGHLIGHTER, ERASER };
typedef struct { InkLook look; int hl; uint32_t color; const uint32_t *colors; int straight; } Pen; // straight: lines only
static const uint32_t INK_COLORS[] = { 0x1f2328, 0x1d5fd1, 0xd1361d, 0x178a3c };
static const uint32_t HL_COLORS[] = { 0xffd400, 0x7ee07e, 0xff8fc7, 0x7cc7ff };
static Pen pens[3] = {
  [MARKER] = { { 12, 30, 8, 180, 0, 40, 40, 0, 0, 0 }, 0, 0x1d5fd1, INK_COLORS },
  [NIB] = { { 12, 14, 4, 80, 0, 3, 6, 1, 40, 0 }, 0, 0x1f2328, INK_COLORS },
  [HIGHLIGHTER] = { { 22, 10, 6, 180, 0, 0, 0, 1, 75, 0.16 }, 1, 0xffd400, HL_COLORS, 0 },
};
static Pen pen_defaults[3]; // as above, for "Reset this pen"
// The pen panel's settings (app.js: THICKNESS_PRESETS, SLIDERS, SHARP_ENDS)
static const double THICKNESS[3][3] = { { 5, 12, 20 }, { 6, 12, 18 }, { 12, 22, 32 } };
#define SHARP_ENDS 40 // the taper "Sharp ends" turns on, for pens with none by default

// ---- State ----

typedef struct { InkPts pts; InkLook look; uint32_t color; int hl, alive, pen, fill; Rect box; Shape *shape; } Stroke; // shape: a snapped shape, not ink
typedef struct { int *ids, n, alive; } Op; // these strokes became alive (drawn, redone) or not (erased, cleared)
typedef struct { double x, y; } P2;

static struct {
  Display *dpy; int screen; Window root, win; Visual *visual; Colormap cmap; int depth, argb, compositor;
  int W, H, win_x, win_y;            // the board's size and where it is on the screen
  int mapped, unmap_expected;        // the board is shown; we hid it ourselves
  XImage *img; XShmSegmentInfo shm; int use_shm, shm_busy, shm_event; GC gc;
  int xi_opcode;
  Atom a_toggle, a_owner, a_delete, a_opacity, a_wm_state, a_work[5]; // a_work: the work area's properties
  Cursor cur_draw, cur_erase;

  uint32_t *fb, *ink, *hl, *bg; // premultiplied ARGB; bg: the screen under us, when there's no compositor
  Cover live, tip, fx;          // the stroke being drawn: settled part, the rest; cursor marks
  uint32_t fx_color;
  Rect dirty, tip_box, fx_box, live_box;

  Stroke *strokes; int nstrokes, cap_strokes;
  Op *ops; int nops, cap_ops, undone; // ops[nops - undone ..] can be redone
  int erased_cap; Op erasing;

  int tool, drawing, paper, running, show_fps, bench, backdrop_failed, clearing;
  int show_string, erase_hl_only, fill, reshape; // settings; reshape: pens (bits) whose strokes are to be redrawn
  double eraser_r;
  char font[256]; // the font text is in, for the diagnostics
  double board_opacity; // animated; applied by the compositor

  // the stroke or erasing under way
  struct {
    int active, erase, touch, finishing; long id;
    Pen *pen; Fitter *fitter; InkPts pts; int upto;
    double cx, cy, bx, by, string_len, speed, last_move_t, last_move_local; int changed;
    P2 hist[CURSOR_HISTORY]; int nhist;
    struct { double x, y, t, along; } trail[64]; int ntrail;
    // the end catching up with the pointer once it's lifted
    P2 *path; double *left, total, len0, finish_t0, last_reel; int npath, at;
    // snapping to a shape
    InkPts raw;                  // the points given to the fitter, which shapes are recognised from
    double start_x, start_y, still_x, still_y, still_t, snap_x, snap_y, length; int length_at;
    int snap_tried, too_long, snapped, snap_changed, snap_shown, ring_shown, shift;
    Shape snap;                  // what it snapped to, shown instead of the ink while snapped
  } g;

  double snap_ms; // how long recognising the last shape took
  double next_frame; // when timed work is next due
  long frames; double frame_start, frame_ms_sum, frame_ms_max, fps_t0; long fps_frames; char fps_text[32];
  Rect fps_box;
  char eraser_devices[64]; // device ids whose name has "eraser"
} S;

static double now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void note(const char *fmt, ...) {
  va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
}

static Rect full_rect(void) { return (Rect){ 0, 0, S.W, S.H }; }
static void mark(Rect r) { S.dirty = rect_union(S.dirty, rect_meet(r, full_rect())); }

static void *xalloc(size_t n) {
  void *p = calloc(1, n);
  if (!p) { note("out of memory\n"); exit(1); }
  return p;
}

// The menu's and settings panel's size: 1, 1.25, 1.5 or 2 (the "Menu size" setting).
static double UI = 1;
static int px(double v) { return (int)lround(v * UI); }

// ---- Pixels ----

static inline uint32_t premul(uint32_t rgb, unsigned a) {
  unsigned r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
  return (a << 24) | (((r * a + 127) / 255) << 16) | (((g * a + 127) / 255) << 8) | ((b * a + 127) / 255);
}
// src over dst, both premultiplied.
static inline uint32_t over(uint32_t s, uint32_t d) {
  unsigned sa = s >> 24;
  if (sa == 255 || !d) return s;
  if (!sa) return d;
  unsigned k = 255 - sa;
  uint32_t rb = ((d & 0xff00ff) * k + 0x800080) >> 8 & 0xff00ff, ag = ((d >> 8 & 0xff00ff) * k + 0x800080) & 0xff00ff00;
  return s + (rb | ag);
}
static inline uint32_t scale(uint32_t c, unsigned k) {
  return (((c & 0xff00ff) * k + 0x800080) >> 8 & 0xff00ff) | (((c >> 8 & 0xff00ff) * k + 0x800080) & 0xff00ff00);
}

// Blend a mask in a colour onto a layer, then clear the mask there.
static void stamp(Cover *m, Rect r, uint32_t *layer, uint32_t color) {
  r = rect_meet(r, full_rect());
  for (int y = r.y0; y < r.y1; y++) {
    uint8_t *mp = m->px + (size_t)y * S.W;
    uint32_t *lp = layer + (size_t)y * S.W;
    for (int x = r.x0; x < r.x1; x++) if (mp[x]) { lp[x] = over(premul(color, mp[x]), lp[x]); mp[x] = 0; }
  }
}

static inline uint32_t paper_at(int x, int y) {
  float dx = x + 0.5f - roundf((x + 0.5f) / DOT_SPACING) * DOT_SPACING;
  float dy = y + 0.5f - roundf((y + 0.5f) / DOT_SPACING) * DOT_SPACING;
  float d2 = dx * dx + dy * dy;
  if (d2 > (DOT_RADIUS + 0.5f) * (DOT_RADIUS + 0.5f)) return 0xff000000u | PAPER;
  float c = fminf(1, fmaxf(0, DOT_RADIUS + 0.5f - sqrtf(d2)));
  return over(premul(DOT, (unsigned)(c * 255)), 0xff000000u | PAPER);
}

// ---- Animation ----

// CSS cubic-bezier timing, as Mathboard's animations use.
typedef struct { double x1, y1, x2, y2; } Ease;
static const Ease EASE_OUT = { 0.16, 1, 0.3, 1 }, EASE_IN = { 0.4, 0, 1, 1 }, EASE_IN_CSS = { 0.42, 0, 1, 1 };
static double bezier_at(double a, double b, double t) { return 3 * a * (1 - t) * (1 - t) * t + 3 * b * (1 - t) * t * t + t * t * t; }
static double ease(Ease e, double x) {
  if (x <= 0) return 0;
  if (x >= 1) return 1;
  double lo = 0, hi = 1, t = x;
  for (int i = 0; i < 30; i++) { // bisection on x(t)
    t = (lo + hi) / 2;
    if (bezier_at(e.x1, e.x2, t) < x) lo = t; else hi = t;
  }
  return bezier_at(e.y1, e.y2, t);
}

typedef struct { double *v, from, to, t0, dur; Ease e; void (*done)(void); int on; } Anim;
#define NANIM 32
static Anim anims[NANIM];

// Animate *v to `to` after `delay` ms over `dur` ms, replacing any animation of *v; done() runs at the end.
static void animate(double *v, double to, double dur, double delay, Ease e, void (*done)(void)) {
  Anim *slot = NULL;
  for (int i = 0; i < NANIM; i++) if (anims[i].on && anims[i].v == v) slot = &anims[i];
  for (int i = 0; i < NANIM && !slot; i++) if (!anims[i].on) slot = &anims[i];
  if (!slot || (dur <= 0 && delay <= 0)) { // no room (or no time): jump to the end
    if (slot) slot->on = 0;
    *v = to;
    if (done) done();
    return;
  }
  *slot = (Anim){ v, *v, to, now_ms() + delay, dur, e, done, 1 };
}
static void stop_anim(double *v) { for (int i = 0; i < NANIM; i++) if (anims[i].on && anims[i].v == v) anims[i].on = 0; }
static int animating(void) { for (int i = 0; i < NANIM; i++) if (anims[i].on) return 1; return 0; }

// ---- Board: compositing ----

static const char *GLYPHS = "0123456789.fpsm ";
static const uint16_t FONT[] = { 0x7b6f, 0x2c97, 0x73e7, 0x73cf, 0x5bc9, 0x79cf, 0x79ef, 0x7249, 0x7bef, 0x7bcf, 0x0002,
  0x39e4 /* f */, 0x7be4 /* p */, 0x79cf /* s */, 0x5fed /* m */, 0x0000 };
static void draw_text(int x0, int y0, const char *s, uint32_t color) {
  for (; *s; s++, x0 += 16) {
    const char *g = strchr(GLYPHS, *s);
    if (!g) continue;
    uint16_t bits = FONT[g - GLYPHS];
    for (int r = 0; r < 5; r++) for (int c = 0; c < 3; c++) if (bits >> (14 - (r * 3 + c)) & 1)
      for (int dy = 0; dy < 3; dy++) for (int dx = 0; dx < 3; dx++) {
        int x = x0 + c * 3 + dx, y = y0 + r * 3 + dy;
        if (x >= 0 && y >= 0 && x < S.W && y < S.H) S.fb[(size_t)y * S.W + x] = 0xff000000u | color;
      }
  }
}

static void composite(Rect r) {
  int live = S.g.active && !S.g.erase;
  int livehl = live && S.g.pen->hl, snapped = live && S.g.snapped; // snapped: only the shape (in tip) shows
  uint32_t livec = live ? S.g.pen->color : 0;
  for (int y = r.y0; y < r.y1; y++) {
    size_t row = (size_t)y * S.W;
    uint32_t *out = S.fb + row, *ink = S.ink + row, *hl = S.hl + row, *bg = S.bg ? S.bg + row : NULL;
    uint8_t *lv = S.live.px + row, *tp = S.tip.px + row, *fx = S.fx.px + row;
    for (int x = r.x0; x < r.x1; x++) {
      uint32_t o = S.paper ? paper_at(x, y) : bg ? bg[x] : 0, h = hl[x], k = ink[x];
      if (live) {
        unsigned c = lv[x] > tp[x] && !snapped ? lv[x] : tp[x];
        if (c) { if (livehl) h = over(premul(livec, c), h); else k = over(premul(livec, c), k); }
      }
      if (h) o = over(scale(h, HIGHLIGHT_ALPHA), o);
      if (k) o = over(k, o);
      if (fx[x]) o = over(premul(S.fx_color & 0xffffff, fx[x] * (S.fx_color >> 24) / 255), o);
      out[x] = o;
    }
  }
  if (S.show_fps && !rect_empty(rect_meet(r, S.fps_box))) draw_text(S.fps_box.x0 + 4, S.fps_box.y0 + 4, S.fps_text, 0xd1361d);
}

static void frame_done(void) {
  S.shm_busy = 0;
  double ms = now_ms() - S.frame_start;
  if (S.g.active) { S.frames++; S.frame_ms_sum += ms; if (ms > S.frame_ms_max) S.frame_ms_max = ms; }
  S.fps_frames++;
}

static void present(void) {
  Rect r = rect_meet(S.dirty, full_rect());
  if (rect_empty(r) || S.shm_busy || !S.mapped) return;
  S.frame_start = now_ms();
  composite(r);
  S.dirty = (Rect){ 0, 0, 0, 0 };
  int w = r.x1 - r.x0, h = r.y1 - r.y0;
  if (S.use_shm) {
    XShmPutImage(S.dpy, S.win, S.gc, S.img, r.x0, r.y0, r.x0, r.y0, w, h, True);
    S.shm_busy = 1;
  } else {
    XPutImage(S.dpy, S.win, S.gc, S.img, r.x0, r.y0, r.x0, r.y0, w, h);
    XSync(S.dpy, False);
    frame_done();
  }
  XFlush(S.dpy);
}

// ---- Strokes and history ----

static void render_icons(void);

// Draws a kept stroke, ink or shape, into a mask.
static void raster_stroke(const Stroke *st, Cover *m, Rect clip) {
  if (st->shape) shape_raster(st->shape, st->look.size, st->fill, m, clip);
  else ink_raster(st->pts.p, st->pts.n, &st->look, 0, st->pts.n, INK_OUTLINE_TOLERANCE, m, clip);
}

static void redraw_region(Rect r) {
  r = rect_meet(r, full_rect());
  if (rect_empty(r)) return;
  for (int y = r.y0; y < r.y1; y++) {
    memset(S.ink + (size_t)y * S.W + r.x0, 0, (size_t)(r.x1 - r.x0) * 4);
    memset(S.hl + (size_t)y * S.W + r.x0, 0, (size_t)(r.x1 - r.x0) * 4);
  }
  for (int i = 0; i < S.nstrokes; i++) {
    Stroke *st = &S.strokes[i];
    Rect b = rect_meet(st->box, r);
    if (!st->alive || rect_empty(b)) continue;
    raster_stroke(st, &S.live, b);
    stamp(&S.live, b, st->hl ? S.hl : S.ink, st->color);
  }
  mark(r);
}

static void push_op(int *ids, int n, int alive) {
  for (int i = S.nops - S.undone; i < S.nops; i++) free(S.ops[i].ids); // a new change drops what could be redone
  S.nops -= S.undone; S.undone = 0;
  if (S.nops == S.cap_ops) { S.cap_ops = S.cap_ops ? S.cap_ops * 2 : 64; S.ops = realloc(S.ops, sizeof(Op) * S.cap_ops); }
  S.ops[S.nops++] = (Op){ ids, n, alive };
}

static void apply_op(Op *op, int forward) {
  Rect r = { 0, 0, 0, 0 };
  for (int i = 0; i < op->n; i++) {
    Stroke *st = &S.strokes[op->ids[i]];
    st->alive = forward ? op->alive : !op->alive;
    r = rect_union(r, st->box);
  }
  redraw_region(r);
}

static int add_stroke(InkPts pts, const Pen *pen) {
  if (S.nstrokes == S.cap_strokes) { S.cap_strokes = S.cap_strokes ? S.cap_strokes * 2 : 256; S.strokes = realloc(S.strokes, sizeof(Stroke) * S.cap_strokes); }
  S.strokes[S.nstrokes] = (Stroke){ pts, pen->look, pen->color, pen->hl, 1, (int)(pen - pens), 0, ink_bounds(pts.p, pts.n, &pen->look), NULL };
  return S.nstrokes++;
}

static int add_shape(const Shape *shape, const Pen *pen) {
  int id = add_stroke((InkPts){ 0 }, pen);
  Stroke *st = &S.strokes[id];
  st->shape = malloc(sizeof(Shape));
  *st->shape = *shape;
  st->box = shape_bounds(shape, pen->look.size);
  st->fill = S.fill; // filled if Fill shapes was on when it was drawn
  return id;
}

// ---- The stabiliser (a port of app.js) ----

static void emit(double t) {
  double bx = S.g.bx, by = S.g.by, along = 0;
  if (S.g.ntrail) {
    double d = hypot(bx - S.g.trail[S.g.ntrail - 1].x, by - S.g.trail[S.g.ntrail - 1].y);
    if (d < 0.5) return;
    along = S.g.trail[S.g.ntrail - 1].along + d;
  }
  if (S.g.ntrail == 64) { memmove(S.g.trail, S.g.trail + 32, sizeof(S.g.trail[0]) * 32); S.g.ntrail = 32; }
  S.g.trail[S.g.ntrail].x = bx; S.g.trail[S.g.ntrail].y = by; S.g.trail[S.g.ntrail].t = t; S.g.trail[S.g.ntrail].along = along;
  S.g.ntrail++;
  int i = S.g.ntrail - 1;
  while (i > 0 && t - S.g.trail[i - 1].t <= SPEED_WINDOW_MS) i--;
  int fi = i == S.g.ntrail - 1 ? (i - 1 > 0 ? i - 1 : 0) : i;
  double dt = t - S.g.trail[fi].t;
  if (dt >= 8) S.g.speed = (along - S.g.trail[fi].along) / dt;
  InkPt p = { round(bx * 10) / 10, round(by * 10) / 10, round(S.g.speed * 1000) / 1000 };
  fitter_add(S.g.fitter, p);
  pts_push(&S.g.raw, p);
  S.g.changed = 1;
}

static double string_length(void) {
  double full = S.g.pen->look.stabilizer;
  int n = S.g.nhist;
  if (!full || n < 2) return 0;
  P2 *H = S.g.hist;
  double span = fmax(MIN_TURN_SPAN, full * TURN_SPAN_PER_PX), travelled = 0;
  int mid = -1, start = -1;
  for (int i = n - 1; i > 0; i--) {
    travelled += hypot(H[i].x - H[i - 1].x, H[i].y - H[i - 1].y);
    if (mid < 0 && travelled >= span / 2) mid = i - 1;
    if (travelled >= span) { start = i - 1; break; }
  }
  double target = full;
  if (start >= 0) {
    double turn = fabs(atan2(H[n - 1].y - H[mid].y, H[n - 1].x - H[mid].x) - atan2(H[mid].y - H[start].y, H[mid].x - H[start].x));
    if (turn > M_PI) turn = 2 * M_PI - turn;
    target = full * fmax(MIN_STRING, fmin(1, 1 - (turn - TURN_IGNORE) / TURN_FULL));
  }
  double step = hypot(H[n - 1].x - H[n - 2].x, H[n - 1].y - H[n - 2].y);
  S.g.string_len = target < S.g.string_len ? fmax(target, S.g.string_len - step * STRING_SHRINK)
                                           : fmin(target, S.g.string_len + step * STRING_GROW);
  return S.g.string_len;
}

static void pull(double t) {
  double dx = S.g.cx - S.g.bx, dy = S.g.cy - S.g.by, d = hypot(dx, dy), len = string_length();
  if (d <= len) return;
  double k = (d - len) / d;
  S.g.bx += dx * k; S.g.by += dy * k;
  emit(t);
}

static void reel(double t) {
  double dx = S.g.cx - S.g.bx, dy = S.g.cy - S.g.by;
  if (hypot(dx, dy) < 0.5) return;
  S.g.bx += dx * REEL_PER_FRAME; S.g.by += dy * REEL_PER_FRAME;
  emit(t);
}

// The path the brush still has to follow to reach the pointer: the pointer's own recent path, from where it
// passed closest to the brush (catchUpPoints and catchUpPlan). Returns 0 if the brush is already there.
// Where in the pointer's recent path it passed closest to the brush: the brush still has to go on from there.
static int catch_up_from(void) {
  P2 *C = S.g.hist, b = { S.g.bx, S.g.by };
  int n = S.g.nhist, from = n - 1;
  double best = INFINITY, walked = 0, limit = S.g.pen->look.stabilizer * 3 + 20;
  for (int i = n - 1; i >= 0 && walked <= limit; i--) {
    double d = hypot(C[i].x - b.x, C[i].y - b.y);
    if (d < best) { best = d; from = i; }
    if (i > 0) walked += hypot(C[i].x - C[i - 1].x, C[i].y - C[i - 1].y);
  }
  return from;
}

static int catch_up_plan(void) {
  P2 *C = S.g.hist, b = { S.g.bx, S.g.by };
  int n = S.g.nhist, from = catch_up_from();
  if (from + 1 >= n) return 0;
  int cap = 64, np = 0;
  P2 *path = malloc(sizeof(P2) * cap), prev = b;
  const double step = 1.5;
  for (int i = from + 1; i < n; i++) {
    P2 p = C[i];
    int k = (int)ceil(hypot(p.x - prev.x, p.y - prev.y) / step);
    if (k < 1) k = 1;
    for (int j = 1; j <= k; j++) {
      if (np == cap) { cap *= 2; path = realloc(path, sizeof(P2) * cap); }
      path[np++] = (P2){ prev.x + (p.x - prev.x) * j / k, prev.y + (p.y - prev.y) * j / k };
    }
    prev = p;
  }
  double *left = calloc(np, sizeof(double));
  for (int i = np - 2; i >= 0; i--) left[i] = left[i + 1] + hypot(path[i + 1].x - path[i].x, path[i + 1].y - path[i].y);
  S.g.path = path; S.g.left = left; S.g.npath = np; S.g.at = 0;
  S.g.total = left[0] + step; S.g.len0 = S.g.string_len;
  S.g.finish_t0 = now_ms();
  return 1;
}

static void catch_up_step(double t) {
  P2 c = S.g.path[S.g.at];
  double len = S.g.len0 * S.g.left[S.g.at] / S.g.total;
  S.g.at++;
  double dx = c.x - S.g.bx, dy = c.y - S.g.by, d = hypot(dx, dy);
  if (d <= len) return;
  S.g.bx += dx * (d - len) / d; S.g.by += dy * (d - len) / d;
  emit(t);
}

// ---- Strokes being drawn ----

static double event_now(void) { return S.g.last_move_t + (now_ms() - S.g.last_move_local); } // on the X server's clock

static void set_fx_box(Rect r) { mask_clear(&S.fx, S.fx_box); mark(S.fx_box); S.fx_box = r; mark(r); }

// A ring one pixel wide into the fx mask.
static void fx_ring(double cx, double cy, double r, Rect box) {
  Rect in = rect_meet(box, full_rect());
  for (int y = in.y0; y < in.y1; y++)
    for (int x = in.x0; x < in.x1; x++) {
      float c = 1 - fabsf(hypotf(x + 0.5f - (float)cx, y + 0.5f - (float)cy) - (float)r);
      uint8_t *p = &S.fx.px[(size_t)y * S.W + x], v = c > 0 ? (uint8_t)(c * 255) : 0;
      if (v > *p) *p = v;
    }
}

static int hits(const Stroke *st, double x, double y, double reach) {
  Rect b = st->box;
  if (x < b.x0 - reach || x > b.x1 + reach || y < b.y0 - reach || y > b.y1 + reach) return 0;
  if (st->shape) return shape_hits(st->shape, x, y, reach);
  const InkPt *p = st->pts.p;
  if (st->pts.n == 1) return hypot(x - p[0].x, y - p[0].y) <= reach;
  for (int i = 1; i < st->pts.n; i++) {
    double dx = p[i].x - p[i - 1].x, dy = p[i].y - p[i - 1].y, l2 = dx * dx + dy * dy;
    double t = l2 ? fmax(0, fmin(1, ((x - p[i - 1].x) * dx + (y - p[i - 1].y) * dy) / l2)) : 0;
    if (hypot(x - (p[i - 1].x + dx * t), y - (p[i - 1].y + dy * t)) <= reach) return 1;
  }
  return 0;
}

static void erase_at(double x, double y) {
  S.g.cx = x; S.g.cy = y;
  Rect r = { 0, 0, 0, 0 };
  for (int i = 0; i < S.nstrokes; i++) {
    Stroke *st = &S.strokes[i];
    if (!st->alive || (S.erase_hl_only && !st->hl) || !hits(st, x, y, S.eraser_r + st->look.size / 2)) continue;
    st->alive = 0;
    if (S.erasing.n == S.erased_cap) { S.erased_cap = S.erased_cap ? S.erased_cap * 2 : 32; S.erasing.ids = realloc(S.erasing.ids, sizeof(int) * S.erased_cap); }
    S.erasing.ids[S.erasing.n++] = i;
    r = rect_union(r, st->box);
  }
  if (!rect_empty(r)) redraw_region(r);
  Rect box = rect_around(x, y, x, y, S.eraser_r + 2);
  set_fx_box(box);
  fx_ring(x, y, S.eraser_r, box);
  S.fx_color = (115u << 24) | 0x000000;
}

static void finish_stroke(void);

static void set_snapped(int on) { S.g.snapped = on; S.g.snap_changed = 1; }

// A straight line from where the stroke began (Shift, as in Mathboard's straighten).
static void straighten(void) {
  if (S.g.snapped && (S.g.snap.name == SHAPE_LINE || S.g.snap.name == SHAPE_ARROW)) return;
  shape_segment(SHAPE_LINE, (SPt){ S.g.start_x, S.g.start_y }, (SPt){ S.g.cx, S.g.cy }, 1, &S.g.snap);
  set_snapped(1);
}

static void start_gesture(double x, double y, double t, int erase, int touch, long id, int shift) {
  pts_free(&S.g.raw);
  memset(&S.g, 0, sizeof S.g);
  S.g.active = 1; S.g.erase = erase; S.g.touch = touch; S.g.id = id;
  S.g.cx = S.g.bx = x; S.g.cy = S.g.by = y; S.g.last_move_t = t; S.g.last_move_local = now_ms();
  if (erase) { S.erasing = (Op){ NULL, 0, 0 }; S.erased_cap = 0; erase_at(x, y); return; }
  S.g.pen = &pens[S.tool];
  S.g.fitter = fitter_new(&S.g.pen->look);
  S.g.hist[S.g.nhist++] = (P2){ x, y };
  S.g.start_x = S.g.still_x = x; S.g.start_y = S.g.still_y = y; S.g.still_t = t;
  S.tip_box = S.live_box = (Rect){ 0, 0, 0, 0 };
  emit(t);
  if (shift || S.g.pen->straight) straighten();
}

static void move_gesture(double x, double y, double t, int shift) {
  if (S.g.erase) { erase_at(x, y); return; }
  if (S.g.finishing) return;
  S.g.cx = x; S.g.cy = y;
  if (S.g.nhist == CURSOR_HISTORY) { memmove(S.g.hist, S.g.hist + 1, sizeof(P2) * (CURSOR_HISTORY - 1)); S.g.nhist--; }
  S.g.hist[S.g.nhist++] = (P2){ x, y };
  S.g.last_move_t = t; S.g.last_move_local = now_ms();
  if (hypot(x - S.g.still_x, y - S.g.still_y) > SNAP_STILL_PX) { // moving on: hold still again to snap
    S.g.still_x = x; S.g.still_y = y; S.g.still_t = t;
    S.g.snap_tried = 0;
  }
  if (shift || S.g.pen->straight) straighten();
  if (S.g.snapped && (S.g.snap.name == SHAPE_LINE || S.g.snap.name == SHAPE_ARROW)) { // its end follows the pointer
    shape_segment(S.g.snap.name, S.g.snap.path[0].p[0], (SPt){ x, y }, 1, &S.g.snap);
    S.g.snap_changed = 1;
  } else if (S.g.snapped && hypot(x - S.g.snap_x, y - S.g.snap_y) > SNAP_CANCEL_PX) {
    set_snapped(0);
  }
  pull(t);
}

// How far the stroke has gone so far.
static double stroke_length(void) {
  const InkPt *p = S.g.raw.p;
  for (int i = S.g.length_at > 1 ? S.g.length_at : 1; i < S.g.raw.n; i++) S.g.length += hypot(p[i].x - p[i - 1].x, p[i].y - p[i - 1].y);
  S.g.length_at = S.g.raw.n;
  return S.g.length;
}

// Held still long enough: is the stroke, with the rest of the pointer's path, a shape?
static void try_snap(void) {
  int from = catch_up_from(), extra = S.g.nhist - (from + 1), n = S.g.raw.n + (extra > 0 ? extra : 0);
  double *xy = xalloc(sizeof(double) * 2 * (n ? n : 1)), t0 = now_ms();
  for (int i = 0; i < S.g.raw.n; i++) { xy[2 * i] = S.g.raw.p[i].x; xy[2 * i + 1] = S.g.raw.p[i].y; }
  for (int i = 0; i < extra; i++) { xy[2 * (S.g.raw.n + i)] = S.g.hist[from + 1 + i].x; xy[2 * (S.g.raw.n + i) + 1] = S.g.hist[from + 1 + i].y; }
  if (shape_recognize(xy, n, 2, &S.g.snap)) { S.g.snap_x = S.g.cx; S.g.snap_y = S.g.cy; set_snapped(1); }
  free(xy);
  S.snap_ms = now_ms() - t0;
}

// The stabiliser's string from the ink to the pointer, and the ring that fills while holding still, into fx.
static void update_marks(double now) {
  const InkLook *look = &S.g.pen->look;
  double k = (now - S.g.still_t) / SNAP_HOLD_MS;
  int ring = !S.g.finishing && !S.g.snapped && !S.g.snap_tried && !S.g.too_long && k >= HOLD_RING_DELAY && k < 1;
  int string = S.show_string && look->stabilizer > 0 && !S.g.finishing && !S.g.snapped;
  if (!ring && !S.g.ring_shown && !S.g.changed && !S.g.snap_changed) return; // nothing moved
  Rect box = { 0, 0, 0, 0 };
  if (string) box = rect_around(fmin(S.g.bx, S.g.cx), fmin(S.g.by, S.g.cy), fmax(S.g.bx, S.g.cx), fmax(S.g.by, S.g.cy), 5);
  if (ring) box = rect_union(box, rect_around(S.g.cx, S.g.cy, S.g.cx, S.g.cy, 13));
  set_fx_box(box);
  S.fx_color = 0xff000000u | 0x1d5fd1; // strengths are in the mask
  if (string) {
    mask_level(115); // rgba(29, 95, 209, 0.45)
    mask_capsule(&S.fx, S.g.bx, S.g.by, 0.5f, S.g.cx, S.g.cy, 0.5f, box);
    fx_ring(S.g.cx, S.g.cy, 3, box);
  }
  if (ring) { // drawHoldRing: a faint ring 11px round the pointer, 2px wide, filling clockwise from the top
    double p = (k - HOLD_RING_DELAY) / (1 - HOLD_RING_DELAY), a = fmin(1, p * 3);
    mask_level((unsigned)lround(0.18 * a * 255));
    mask_ring(&S.fx, (float)S.g.cx, (float)S.g.cy, 10, 12, box);
    mask_level((unsigned)lround(0.85 * a * 255));
    int steps = (int)ceil(p * 48);
    for (int i = 0; i < steps; i++) {
      double a0 = -M_PI / 2 + p * 2 * M_PI * i / steps, a1 = -M_PI / 2 + p * 2 * M_PI * (i + 1) / steps;
      mask_capsule(&S.fx, (float)(S.g.cx + 11 * cos(a0)), (float)(S.g.cy + 11 * sin(a0)), 1,
                   (float)(S.g.cx + 11 * cos(a1)), (float)(S.g.cy + 11 * sin(a1)), 1, box);
    }
  }
  mask_level(255);
  S.g.ring_shown = ring;
}

// Draw what changed of the stroke under way: newly settled ink for good, the rest afresh, or the shape it snapped
// to. Once a frame.
static void update_live(void) {
  if (!S.g.active || S.g.erase) return;
  double now = event_now();
  if (S.g.finishing) { // timed, so it takes FINISH_MS however fast frames come
    double k = (now_ms() - S.g.finish_t0) / FINISH_MS;
    int due = k >= 1 ? S.g.npath : (int)ceil(S.g.npath * k);
    while (S.g.at < due) catch_up_step(now);
    if (S.g.at >= S.g.npath) { finish_stroke(); return; }
  } else {
    if (S.g.pen->look.cornerAngle < 180 && now - S.g.last_move_t > REST_MS && now_ms() - S.g.last_reel >= 16) {
      S.g.last_reel = now_ms(); // reeling is per 60 Hz frame in Mathboard
      reel(now);
    }
    if (!S.g.too_long && stroke_length() > SNAP_MAX_LENGTH) S.g.too_long = 1;
    if (!S.g.snapped && !S.g.snap_tried && !S.g.too_long && now - S.g.still_t >= SNAP_HOLD_MS) { S.g.snap_tried = 1; try_snap(); }
  }
  const InkLook *look = &S.g.pen->look;
  InkPt *p = S.g.pts.p;
  int n = S.g.pts.n;
  if (S.g.changed) {
    fitter_current(S.g.fitter, &S.g.pts);
    p = S.g.pts.p; n = S.g.pts.n;
    int settled = ink_settled(p, n, fitter_frozen(S.g.fitter), look);
    if (settled > S.g.upto) { // kept even while a shape shows instead, in case it's undone
      int lo = S.g.upto > 0 ? S.g.upto - 1 : 0;
      Rect b = ink_bounds(p + lo, settled - lo, look);
      ink_raster(p, n, look, S.g.upto, settled, INK_OUTLINE_TOLERANCE, &S.live, full_rect());
      if (!S.g.snapped) mark(b);
      S.live_box = rect_union(S.live_box, b);
      S.g.upto = settled;
    }
  }
  if (S.g.changed || S.g.snap_changed) {
    mask_clear(&S.tip, S.tip_box); mark(S.tip_box);
    if (S.g.snapped) {
      S.tip_box = shape_bounds(&S.g.snap, look->size);
      shape_raster(&S.g.snap, look->size, S.fill, &S.tip, rect_meet(S.tip_box, full_rect()));
    } else {
      int lo = S.g.upto > 0 ? S.g.upto - 1 : 0;
      S.tip_box = n > lo ? ink_bounds(p + lo, n - lo, look) : (Rect){ 0, 0, 0, 0 };
      ink_raster(p, n, look, S.g.upto, n, INK_OUTLINE_TOLERANCE, &S.tip, full_rect());
    }
    mark(S.tip_box); S.live_box = rect_union(S.live_box, S.tip_box);
    if (S.g.snapped != S.g.snap_shown) { mark(S.live_box); S.g.snap_shown = S.g.snapped; } // the ink hides or comes back
  }
  update_marks(now);
  S.g.changed = S.g.snap_changed = 0;
}

// Ends the stroke under way, keeping stroke `id` in its place and drawing it for good.
static void keep_stroke(int id) {
  mask_clear(&S.live, S.live_box); mask_clear(&S.tip, S.live_box); mark(S.live_box);
  set_fx_box((Rect){ 0, 0, 0, 0 });
  Stroke *st = &S.strokes[id];
  raster_stroke(st, &S.live, st->box);
  stamp(&S.live, st->box, st->hl ? S.hl : S.ink, st->color);
  mark(st->box);
  int *ids = malloc(sizeof(int)); ids[0] = id;
  push_op(ids, 1, 1);
  render_icons();
}

// The stroke is done: fit it once more, keep it, and draw it for good.
static void finish_stroke(void) {
  InkPts final = { 0 };
  fitter_finish(S.g.fitter, &final);
  fitter_free(S.g.fitter);
  pts_free(&S.g.pts); pts_free(&S.g.raw);
  free(S.g.path); free(S.g.left);
  S.g.active = 0;
  keep_stroke(add_stroke(final, S.g.pen));
}

// The stroke snapped: the shape is kept instead of the ink (finishDraw).
static void finish_shape(void) {
  fitter_free(S.g.fitter);
  pts_free(&S.g.pts); pts_free(&S.g.raw);
  free(S.g.path); free(S.g.left);
  S.g.active = 0;
  keep_stroke(add_shape(&S.g.snap, S.g.pen));
}

// The pointer was lifted: the end of the stroke catches up with it over FINISH_MS, as in Mathboard, or the
// shape it snapped to is kept.
static void end_gesture(void) {
  if (!S.g.active || S.g.finishing) return;
  if (S.g.erase) {
    set_fx_box((Rect){ 0, 0, 0, 0 });
    S.g.active = 0;
    if (S.erasing.n) { push_op(S.erasing.ids, S.erasing.n, 0); render_icons(); } else free(S.erasing.ids);
    S.erasing = (Op){ 0 };
    return;
  }
  if (S.g.snapped && S.g.snap.name == SHAPE_LINE) { // a click with Shift held: no line
    SPt a = S.g.snap.path[0].p[0], b = S.g.snap.path[0].p[1];
    if (hypot(b.x - a.x, b.y - a.y) < 1) set_snapped(0);
  }
  if (S.g.snapped) finish_shape();
  else if (catch_up_plan()) { S.g.finishing = 1; S.g.changed = 1; set_fx_box((Rect){ 0, 0, 0, 0 }); }
  else finish_stroke();
}

// Anything else that happens finishes the stroke at once.
static void settle(void) {
  if (!S.g.active) return;
  if (!S.g.finishing) end_gesture();
  if (S.g.active && S.g.finishing) {
    double t = event_now();
    while (S.g.at < S.g.npath) catch_up_step(t);
    finish_stroke();
  }
}

// ---- The menu ----

// Mathboard's screen menu (style.css, html.screen #toolbar), with its buttons, colours, shadow and icons, laid out
// two wide: the grip across the top, then the buttons in pairs. While drawing is off it folds to the grip, the
// pens and close (the overlay's short menu, overlay/launcher.html), close taking the eraser's place.
enum { R_GRIP, R_MARKER, R_NIB, R_HL, R_ERASER, R_SEP1, R_C0, R_C1, R_C2, R_C3, R_SEP2, R_UNDO, R_REDO, R_SEP3,
       R_PAPER, R_CLEAR, R_SETTINGS, R_HIDE, R_FILL, R_CLOSE, NROWS };
// Sizes at 100%; all of them grow with the menu size (px).
#define COL_W px(36)       // a column is a pen wide
#define COL_X px(5)        // where the first column starts: 4px of padding and a 1px border
#define BAR_W (2 * COL_W + GAP + 2 * COL_X) // two columns, 85px
#define INSET px(6)        // 5px of padding and the border, above the first row and below the last
#define GAP px(3)          // between the bar's items, and between the pens
#define SWATCH_GAP px(2)   // between colours
#define TOOL_H px(38)      // a pen is 36 x 38
#define BTN px(34)         // a button, 34 x 34
#define SWATCH_H px(34)    // a colour, 32 x 34 round an 18px disc
#define SEP_H px(9)        // a line across, 4px clear above and below
#define GRIP_H px(14)      // the dots to drag by
#define RADIUS px(10)      // the bar's corners
#define CELL_RADIUS (8 * UI) // a button's
#define EXTRAS_H TOOL_H    // the short menu's close button, beside the highlighter
#define SHADOW px(36)      // room round the bar for its shadow, when the window can be see-through
#define SAVED_MENU "menu-position"
// --bar, --bar-on, --bar-tool and --bar-fg; the others are black at some alpha: --bar-icon, --bar-faint,
// --bar-hover, --bar-dim, --bar-ring and --bar-sep.
#define BAR 0xf3f1edu
#define BAR_ON 0xe2dfdau
#define BAR_TOOL 0x9fd3deu
#define BAR_FG 0x111111u
enum { ICON_A = 184, FAINT_A = 64, HOVER_A = 15, DIM_A = 128, RING_A = 77, SEP_A = 31 };
// Hovering fades a button's tint in and out (.icon-btn and .tool: 0.12s ease; .swatch: 0.15s ease-out).
static const Ease EASE_CSS = { 0.25, 0.1, 0.25, 1 }, EASE_OUT_CSS = { 0, 0, 0.58, 1 };

static struct {
  Window win; XImage *img; uint32_t *px; int ww, wh, m; // window size; m: the shadow margin
  int x, y;              // the bar's top left corner on the screen
  int row_y[NROWS], row_h[NROWS], full_h, short_h;
  uint32_t *bg, *bgs[2]; // the bar and its shadow at full height (bgs: with and without the colours, drawn once)
  uint32_t *deco, *xdeco; // pre-drawn marks in their own colours (dots, lines, colours), full menu and short menu's extras
  Cover cov, glyph, xglyph; // a scratch mask; the icons, coloured as they're shown (full menu, extras)
  double fold, rows_a, extras_a, sel_x, sel_y; // animated: 0 full .. 1 folded; fading rows; the selected pen's highlight
  double hover[NROWS];   // animated: how lit up each button is by the pointer
  int hovered;           // the button under the pointer, or -1
  int dirty, band_y0, band_y1, key[10], shown_h; // dirty: repaint it all; band: repaint just these rows
  // dragging and throwing
  int dragging, drag_touch; long drag_id; double drag_sx, drag_sy; int drag_mx, drag_my;
  struct { double x, y, t; } track[32]; int ntrack;
  double vx, vy, glide_t, glide_ox, glide_oy, glide_dx, glide_dy; int gliding;
} M;

// ---- The settings panel ----

// Mathboard's pen panel (#pen-panel, beside the menu as in its screen mode) for the pen or eraser it was opened
// for, with the menu's size added at the bottom. It's a window of its own, opened from the settings button or by
// right-clicking a pen, and closed by Esc, a click outside, or the button again. Sizes are CSS px at 100%,
// measured from Mathboard's page; colours are its light theme's.
#define PANEL_W 290
#define PANEL_SHADOW 56 // room round it for --panel-shadow
#define SURFACE 0xffffffu
#define TEXT 0x24262bu
#define MUTED 0x6b6f78u
#define INK 0x14161eu // rgba(20, 22, 30) at: --line .08, --hover .045, --selected .08, --track .14
enum { LINE_A = 20, PHOVER_A = 11, SELECTED_A = 20, TRACK_A = 36 };
enum { W_THICK, W_SLIDER, W_CHECK, W_SIZE, W_RESET };
enum { SL_SIZE, SL_STAB, SL_NIB, SL_ERASER };
enum { CK_SHARP, CK_STRING, CK_STRAIGHT, CK_ERASE_HL };
static const int MENU_SIZES[] = { 100, 125, 150, 200 };
static const char *TOOL_TITLES[] = { "Marker", "Calligraphy nib", "Highlighter", "Eraser" };
static const struct { const char *label, *unit; double min, max, step; } SLIDER[] = {
  [SL_SIZE] = { "Thickness", " px", 1, 40, 0.5 }, [SL_STAB] = { "Stabiliser", " px", 0, 60, 1 },
  [SL_NIB] = { "Nib angle", "\xc2\xb0", 0, 175, 5 }, [SL_ERASER] = { "Size", " px", 3, 40, 1 }, // the eraser's radius, shown across
};
static const char *CHECK_LABEL[] = { "Sharp ends", "Show stabiliser string", "Straight lines", "Erase highlighter only" };

typedef struct { int kind, key; double x, y, w, h; } Widget; // where, in CSS px from the panel's top left
static struct {
  Window win; XImage *img; uint32_t *px, *bg; Cover cov; int ww, wh, m; // window and its buffers
  int open, tool, anchor, side; // whose settings; the menu row it's beside; 1: right of the menu, -1: left
  double h, shown;              // the panel's height (CSS px); animated 0 hidden .. 1 shown
  Widget w[16]; int n, hovered, dragging; // the controls; the one under the pointer, the slider being dragged
  double lines[8]; int nlines;  // the separating lines' y (negative: across the whole panel)
  int dirty;
} P = { .hovered = -1, .dragging = -1 };
static int panel_is_open(void) { return P.open; }
static void panel_toggle(int tool, int anchor);
static void panel_close(void);
static void panel_place(void);

static int is_pen(int r) { return r >= R_MARKER && r <= R_ERASER; }
static int is_swatch(int r) { return r >= R_C0 && r <= R_C3; }
static int is_sep(int r) { return r == R_SEP1 || r == R_SEP2 || r == R_SEP3; }
// Across the bar (inset as in Mathboard's column), or in one of the two columns.
static int row_width(int r) { return r == R_GRIP ? BAR_W - 2 * COL_X - px(8) : is_pen(r) ? COL_W : is_sep(r) ? BAR_W - 2 * COL_X - px(12) : is_swatch(r) ? px(32) : BTN; }
static int col_x(int c) { return COL_X + c * (COL_W + GAP); }
static int row_height(int r) { return r == R_GRIP ? GRIP_H : is_pen(r) ? TOOL_H : is_sep(r) ? SEP_H : is_swatch(r) ? SWATCH_H : BTN; }
static int row_in_short(int r) { return r <= R_HL; }
static int row_selected(int r) { return is_pen(r) && r - R_MARKER == S.tool; }
static int row_disabled(int r) { return (r == R_UNDO && S.nops - S.undone <= 0) || (r == R_REDO && S.undone <= 0); }
static int row_on(int r) { // the paper button while it's on, the settings button while they're open, the current colour
  return (r == R_PAPER && S.paper) || (r == R_FILL && S.fill) || (r == R_SETTINGS && panel_is_open()) || (is_swatch(r) && S.tool < ERASER && pens[S.tool].colors[r - R_C0] == pens[S.tool].color);
}
static int row_hoverable(int r) { return r >= 0 && r != R_GRIP && !is_sep(r) && !row_disabled(r); }

// The menu's lines, top to bottom: one row across ({ row, -1 }), a pair, or one in the right column ({ -1, row }).
static const int LINES[][2] = { { R_GRIP, -1 }, { R_MARKER, R_NIB }, { R_HL, R_ERASER }, { R_SEP1, -1 }, { R_C0, R_C1 }, { R_C2, R_C3 },
                                { R_SEP2, -1 }, { R_UNDO, R_REDO }, { R_SEP3, -1 }, { R_PAPER, R_CLEAR }, { R_SETTINGS, R_HIDE }, { R_FILL, R_CLOSE } };
#define NLINES (int)(sizeof LINES / sizeof LINES[0])
// Which column a row is in, or -1 across the bar.
static int row_col(int r) {
  for (int l = 0; l < NLINES; l++) {
    if (LINES[l][1] == r) return 1;
    if (LINES[l][0] == r) return LINES[l][1] >= 0 ? 0 : -1;
  }
  return -1;
}

// Lays the lines out with Mathboard's gaps (3px, 2px between colours). The colours, the line after them and Fill
// shapes are for pens only.
static void layout_menu(int tool) {
  int y = INSET, prev = -1;
  for (int l = 0; l < NLINES; l++) {
    int a = -1, shown = 0;
    for (int k = 0; k < 2; k++) { // a line shows if either of its rows does
      int r = LINES[l][k];
      if (r >= 0 && (tool != ERASER || !(is_swatch(r) || r == R_SEP2 || r == R_FILL))) { shown = 1; if (a < 0) a = r; }
    }
    if (shown && prev >= 0) y += is_swatch(a) && is_swatch(prev) ? SWATCH_GAP : GAP;
    for (int k = 0; k < 2; k++) {
      int r = LINES[l][k];
      if (r < 0) continue;
      M.row_h[r] = shown && (tool != ERASER || !(is_swatch(r) || r == R_SEP2 || r == R_FILL)) ? row_height(r) : 0;
      M.row_y[r] = y;
    }
    if (shown) { y += row_height(a); prev = a; }
  }
  M.full_h = y + INSET;
  M.short_h = M.row_y[R_HL] + TOOL_H + INSET;
}

// A box w wide, centred in column c (or across the bar, c = -1).
static Rect placed(int c, int w, int y0, int h) {
  int x = c < 0 ? (BAR_W - w) / 2 : col_x(c) + (COL_W - w) / 2;
  return (Rect){ M.m + x, y0, M.m + x + w, y0 + h };
}
// A row's own box in the window (in the full menu), and the short menu's close button in its own buffers.
static Rect row_rect(int r) { return placed(row_col(r), row_width(r), M.m + M.row_y[r], M.row_h[r]); }
static Rect extras_close(void) { return placed(1, BTN, M.m + (EXTRAS_H - BTN) / 2, BTN); }
static double bar_height(void) { return M.full_h + (M.short_h - M.full_h) * M.fold; }
static int extras_shift(int h) { return h - INSET - EXTRAS_H; } // where the extras' buffers are placed, bar height h

// Blend what's in the scratch mask, inside `r`, onto `dst` (window-sized) in a colour, and clear the mask there.
static void fill_cov(uint32_t *dst, Rect r, uint32_t color, unsigned alpha) {
  r = rect_meet(r, (Rect){ 0, 0, M.ww, M.wh });
  for (int y = r.y0; y < r.y1; y++) for (int x = r.x0; x < r.x1; x++) {
    size_t i = (size_t)y * M.ww + x;
    if (M.cov.px[i]) { dst[i] = over(premul(color, M.cov.px[i] * alpha / 255), dst[i]); M.cov.px[i] = 0; }
  }
}

// Draws row r's marks into box c: the icon into `glyph`, everything with a colour of its own into `deco`.
static void draw_row(int r, uint32_t *deco, Cover *glyph, Rect c) {
  static const char *ICON[NROWS] = { [R_MARKER] = "pen", [R_NIB] = "pen-tool", [R_HL] = "highlighter", [R_ERASER] = "eraser",
    [R_UNDO] = "undo-2", [R_REDO] = "redo-2", [R_PAPER] = "grip", [R_CLEAR] = "trash-2", [R_SETTINGS] = "sliders-horizontal", [R_FILL] = "paint-bucket", [R_HIDE] = "mouse-pointer-2", [R_CLOSE] = "x" };
  float cx = (c.x0 + c.x1) / 2.0f, cy = (c.y0 + c.y1) / 2.0f;
  if (r == R_GRIP) { // .grip: dots 7px apart, centred, cut off at the edges (radial-gradient, 1.3px solid to 1.8px)
    for (int y = c.y0; y < c.y1; y++) for (int x = c.x0; x < c.x1; x++) {
      float k = (float)UI, dx = fmodf(fabsf(x + 0.5f - cx), 7 * k), dy = fmodf(fabsf(y + 0.5f - cy), 7 * k);
      float d = hypotf(fminf(dx, 7 * k - dx), fminf(dy, 7 * k - dy)), a = fminf(1, fmaxf(0, (1.8f * k - d) / (0.5f * k)));
      if (a > 0) deco[(size_t)y * M.ww + x] = premul(0, (unsigned)lroundf(a * DIM_A));
    }
  } else if (is_sep(r)) {
    for (int y = c.y0 + px(4); y < c.y0 + px(4) + (px(1) > 0 ? px(1) : 1); y++)
      for (int x = c.x0; x < c.x1; x++) deco[(size_t)y * M.ww + x] = premul(0, SEP_A);
  } else if (is_swatch(r)) {
    if (S.tool >= ERASER) return;
    uint32_t col = pens[S.tool].colors[r - R_C0];
    float k = (float)UI;
    if (row_on(r)) { mask_disc(&M.cov, cx, cy, 13 * k, c); fill_cov(deco, c, BAR_FG, 255); mask_disc(&M.cov, cx, cy, 11 * k, c); fill_cov(deco, c, BAR_ON, 255); }
    mask_disc(&M.cov, cx, cy, 9 * k, c); fill_cov(deco, c, col, 255);
    mask_ring(&M.cov, cx, cy, 7.5f * k, 9 * k, c); fill_cov(deco, c, 0, RING_A);
  } else if (ICON[r]) {
    float k = (float)UI, top = c.y0 + (c.y1 - c.y0 - 20 * k) / 2.0f - (is_pen(r) ? 2 * k : 0); // a pen's icon sits 2px up, over its colour
    icon_stroke(glyph, ICON[r], cx - 10 * k, top, 20 * k, 1.75f, c);
    if (is_pen(r) && r != R_ERASER) { // .tool::after: the pen's colour, 12 x 3 and 4px from the bottom, with a ring
      float y1 = c.y1 - 4 * k, y0 = y1 - 3 * k;
      mask_roundrect(&M.cov, cx - 7 * k, y0 - k, cx + 7 * k, y1 + k, 2.5f * k, c); fill_cov(deco, c, 0, RING_A);
      mask_roundrect(&M.cov, cx - 6 * k, y0, cx + 6 * k, y1, 1.5f * k, c); fill_cov(deco, c, pens[r - R_MARKER].color, 255);
    }
  }
}

// Gaussian blur of an alpha mask, in place: three box blurs each way, which come within a few percent of it
// (a CSS shadow's blur is a Gaussian of half its radius) at a cost that doesn't grow with the radius.
static void blur(float *a, int w, int h, double sigma) {
  int sizes[3];
  double ideal = sqrt(12 * sigma * sigma / 3 + 1);
  int wl = (int)floor(ideal);
  if (wl % 2 == 0) wl--;
  int m = (int)lround((12 * sigma * sigma - 3 * wl * wl - 12 * wl - 9) / (-4.0 * wl - 4));
  for (int i = 0; i < 3; i++) sizes[i] = i < m ? wl : wl + 2;
  int n = w > h ? w : h;
  float *line = xalloc(sizeof(float) * n), *out = xalloc(sizeof(float) * n);
  for (int pass = 0; pass < 2; pass++) {
    int len = pass ? h : w, lines = pass ? w : h;
    size_t step = pass ? (size_t)w : 1;
    for (int l = 0; l < lines; l++) {
      float *base = pass ? a + l : a + (size_t)l * w;
      for (int i = 0; i < len; i++) line[i] = base[i * step];
      for (int b = 0; b < 3; b++) {
        int r = (sizes[b] - 1) / 2;
        float sum = 0, k = 1.0f / sizes[b];
        for (int i = 0; i < r && i < len; i++) sum += line[i];
        for (int i = 0; i < len; i++) { // a running sum over [i - r, i + r]; outside counts as nothing
          if (i + r < len) sum += line[i + r];
          if (i - r - 1 >= 0) sum -= line[i - r - 1];
          out[i] = sum * k;
        }
        memcpy(line, out, sizeof(float) * len);
      }
      for (int i = 0; i < len; i++) base[i * step] = line[i];
    }
  }
  free(line); free(out);
}

// The bar at full height, with its shadow when the window can be see-through
// (box-shadow: 0 2px 6px rgba(0,0,0,.3), 0 8px 24px rgba(0,0,0,.35)). Drawn once for each layout.
static void render_bar(void) {
  int which = S.tool == ERASER;
  if (!M.bgs[which]) {
    size_t n = (size_t)M.ww * M.wh;
    uint32_t *bg = M.bgs[which] = xalloc(n * 4);
    Rect all = { 0, 0, M.ww, M.wh };
    float x0 = M.m, y0 = M.m, x1 = M.m + BAR_W, y1 = M.m + M.full_h;
    if (M.m) {
      float *near = xalloc(n * sizeof(float)), *far = xalloc(n * sizeof(float));
      mask_roundrect(&M.cov, x0, y0 + 2 * UI, x1, y1 + 2 * UI, RADIUS, all);
      for (size_t i = 0; i < n; i++) { near[i] = M.cov.px[i] / 255.0f; M.cov.px[i] = 0; }
      mask_roundrect(&M.cov, x0, y0 + 8 * UI, x1, y1 + 8 * UI, RADIUS, all);
      for (size_t i = 0; i < n; i++) { far[i] = M.cov.px[i] / 255.0f; M.cov.px[i] = 0; }
      blur(near, M.ww, M.wh, 3 * UI); blur(far, M.ww, M.wh, 12 * UI);
      for (size_t i = 0; i < n; i++) {
        float a = 0.3f * near[i], b = 0.35f * far[i];
        bg[i] = premul(0, (unsigned)lroundf(fminf(1, a + b * (1 - a)) * 255));
      }
      free(near); free(far);
    }
    mask_roundrect(&M.cov, x0, y0, x1, y1, RADIUS, all); fill_cov(bg, all, BAR, 255);
  }
  M.bg = M.bgs[which];
}

static void mark_menu_rows(int y0, int y1) {
  if (M.band_y1 <= M.band_y0) { M.band_y0 = y0; M.band_y1 = y1; return; }
  if (y0 < M.band_y0) M.band_y0 = y0;
  if (y1 > M.band_y1) M.band_y1 = y1;
}
static void mark_menu_row(int r) {
  Rect c = row_rect(r);
  mark_menu_rows(c.y0, c.y1);
  if (r == R_CLOSE) { Rect e = extras_close(); int dy = extras_shift((int)lround(bar_height())); mark_menu_rows(e.y0 + dy, e.y1 + dy); }
}

// Pre-draws the icons, when what they show has changed.
static void render_icons(void) {
  int key[10] = { S.tool, S.paper, S.nops - S.undone > 0, S.undone > 0, (int)pens[0].color, (int)pens[1].color, (int)pens[2].color, panel_is_open(), px(100), S.fill };
  if (!memcmp(key, M.key, sizeof key)) return;
  int relayout = key[0] != M.key[0] && (key[0] == ERASER || M.key[0] == ERASER || M.key[0] < 0);
  memcpy(M.key, key, sizeof key);
  if (relayout) { layout_menu(S.tool); render_bar(); }
  size_t n = (size_t)M.ww * M.wh;
  memset(M.deco, 0, n * 4); memset(M.xdeco, 0, n * 4);
  memset(M.glyph.px, 0, n); memset(M.xglyph.px, 0, n);
  for (int r = 0; r < NROWS; r++) if (M.row_h[r]) draw_row(r, M.deco, &M.glyph, row_rect(r));
  // the short menu's close button, at the top of its own buffers (placed at the bar's bottom, by the highlighter)
  draw_row(R_CLOSE, M.xdeco, &M.xglyph, extras_close());
  M.dirty = 1;
}

static void set_menu_shape(int h) {
  // Clicks only land on the bar; without a compositor the window is also cut to its rounded outline.
  XRectangle in = { (short)M.m, (short)M.m, BAR_W, (unsigned short)h };
  XShapeCombineRectangles(S.dpy, M.win, ShapeInput, 0, 0, &in, 1, ShapeSet, Unsorted);
  if (S.argb) return;
  XRectangle rs[2 * RADIUS + 1];
  int n = 0;
  for (int y = 0; y < RADIUS; y++) {
    float dy = RADIUS - y - 0.5f;
    int inset = (int)ceilf(RADIUS - sqrtf(fmaxf(0, RADIUS * RADIUS - dy * dy)));
    rs[n++] = (XRectangle){ (short)inset, (short)y, (unsigned short)(BAR_W - 2 * inset), 1 };
    rs[n++] = (XRectangle){ (short)inset, (short)(h - 1 - y), (unsigned short)(BAR_W - 2 * inset), 1 };
  }
  rs[n++] = (XRectangle){ 0, RADIUS, BAR_W, (unsigned short)(h - 2 * RADIUS) };
  XShapeCombineRectangles(S.dpy, M.win, ShapeBounding, 0, 0, rs, n, ShapeSet, Unsorted);
}

static inline uint32_t mix(uint32_t a, uint32_t b, unsigned k) { return k >= 255 ? b : k == 0 ? a : scale(a, 255 - k) + scale(b, k); }

// Paints one button into `c` (clipped to `clip`) at opacity `a`: its background, its colour marks, then its icon.
// The marks are read `dy` rows up in deco and glyph.
static void paint_row(int r, Rect c, Rect clip, unsigned a, const uint32_t *deco, const Cover *glyph, int dy) {
  clip = rect_meet(c, clip);
  if (rect_empty(clip)) return;
  unsigned hov = (unsigned)lround(fmin(1, fmax(0, M.hover[r])) * 255);
  if (row_disabled(r)) hov = 0;
  // background: --bar-on while on, the hover tint otherwise (none on the current pen: its highlight is under it)
  if (row_on(r)) { mask_roundrect(&M.cov, c.x0, c.y0, c.x1, c.y1, CELL_RADIUS, clip); fill_cov(M.px, clip, BAR_ON, a); }
  else if (hov && !row_selected(r)) { mask_roundrect(&M.cov, c.x0, c.y0, c.x1, c.y1, CELL_RADIUS, clip); fill_cov(M.px, clip, 0, HOVER_A * hov / 255 * a / 255); }
  // the icon: --bar-icon, or --bar-fg when hovered, on or the current pen (as long as the full menu shows); --bar-faint when disabled
  unsigned lit = row_on(r) ? 255 : hov;
  if (row_selected(r) && M.rows_a * 255 > lit) lit = (unsigned)lround(M.rows_a * 255);
  unsigned base = row_disabled(r) ? FAINT_A : ICON_A;
  for (int y = clip.y0; y < clip.y1; y++) {
    uint32_t *d = M.px + (size_t)y * M.ww;
    const uint32_t *s = deco + (size_t)(y - dy) * M.ww;
    const uint8_t *g = glyph->px + (size_t)(y - dy) * M.ww;
    for (int x = clip.x0; x < clip.x1; x++) {
      if (s[x]) d[x] = over(a == 255 ? s[x] : scale(s[x], a), d[x]);
      if (g[x]) {
        uint32_t ic = mix(premul(0, g[x] * base / 255), premul(BAR_FG, g[x]), lit);
        d[x] = over(a == 255 ? ic : scale(ic, a), d[x]);
      }
    }
  }
}

// Paints the menu: all of it, or only the rows a hover changed.
static void paint_menu(void) {
  int h = (int)lround(bar_height()), H = h + 2 * M.m, full = M.full_h + 2 * M.m;
  if (h != M.shown_h) M.dirty = 1;
  if (!M.dirty && M.band_y1 <= M.band_y0) return;
  int y0 = M.dirty ? 0 : M.band_y0, y1 = M.dirty ? M.wh : M.band_y1;
  if (y0 < 0) y0 = 0;
  if (y1 > M.wh) y1 = M.wh;
  M.dirty = 0; M.band_y0 = M.band_y1 = 0;
  Rect band = { 0, y0, M.ww, y1 };
  int tail = RADIUS + 2 * M.m + px(4); // the rounded bottom (and its shadow), moved up as the bar shortens
  if (tail > H) tail = H;
  unsigned rows = (unsigned)lround(M.rows_a * 255), extras = (unsigned)lround(M.extras_a * 255);
  for (int y = y0; y < y1; y++) {
    uint32_t *d = M.px + (size_t)y * M.ww;
    if (y >= H) { memset(d, 0, (size_t)M.ww * 4); continue; }
    int src = y < H - tail ? y : full - (H - y);
    memcpy(d, M.bg + (size_t)src * M.ww, (size_t)M.ww * 4);
  }
  Rect bar = { M.m, M.m, M.m + BAR_W, M.m + h - INSET }; // what rows can show in: the bar, less its bottom padding
  bar = rect_meet(bar, band);
  // the current pen's highlight, sliding between pens (.tool-glide); not in the short menu
  if (S.tool <= ERASER && rows) {
    float x0 = (float)(M.m + M.sel_x), y0 = (float)(M.m + M.sel_y);
    Rect cell = rect_meet(rect_around(x0, y0, x0 + COL_W, y0 + TOOL_H, 0), bar);
    mask_roundrect(&M.cov, x0, y0, x0 + COL_W, y0 + TOOL_H, CELL_RADIUS, cell);
    fill_cov(M.px, cell, BAR_TOOL, rows);
  }
  for (int r = 0; r < NROWS; r++) {
    if (!M.row_h[r]) continue;
    unsigned a = row_in_short(r) ? 255 : rows;
    if (a) paint_row(r, row_rect(r), bar, a, M.deco, &M.glyph, 0);
  }
  if (extras) { // the short menu's close button, at the bottom of the bar
    int dy = extras_shift(h);
    Rect clip = rect_meet((Rect){ M.m, M.m, M.m + BAR_W, M.m + h }, band), close = extras_close();
    close.y0 += dy; close.y1 += dy;
    paint_row(R_CLOSE, close, clip, extras, M.xdeco, &M.xglyph, dy);
  }
  if (h != M.shown_h) { set_menu_shape(h); M.shown_h = h; }
  XPutImage(S.dpy, M.win, S.gc, M.img, 0, y0, 0, y0, M.ww, y1 - y0);
}

// Which button is at (x, y) in the window, or -1. Only the buttons' own boxes count, as in Mathboard.
static int menu_row_at(double x, double y) {
  int h = (int)lround(bar_height());
  if (x < M.m || x >= M.m + BAR_W || y < M.m || y >= M.m + h) return -1;
  int folded = !S.drawing && M.fold >= 0.5;
  for (int r = 0; r < NROWS; r++) {
    if (!M.row_h[r] || (folded && !row_in_short(r))) continue;
    Rect c = row_rect(r);
    if (x >= c.x0 && x < c.x1 && y >= c.y0 && y < c.y1) return r;
  }
  if (folded) {
    Rect c = extras_close();
    int dy = extras_shift(h);
    if (x >= c.x0 && x < c.x1 && y >= c.y0 + dy && y < c.y1 + dy) return R_CLOSE;
  }
  return -1;
}

// The pointer moved over the menu (or left it: r = -1): light up the button under it.
static void set_hover(int r) {
  if (!row_hoverable(r)) r = -1;
  if (r == M.hovered) return;
  int old = M.hovered;
  M.hovered = r;
  if (old >= 0) animate(&M.hover[old], 0, is_swatch(old) ? 150 : 120, 0, is_swatch(old) ? EASE_OUT_CSS : EASE_CSS, NULL);
  if (r >= 0) animate(&M.hover[r], 1, is_swatch(r) ? 150 : 120, 0, is_swatch(r) ? EASE_OUT_CSS : EASE_CSS, NULL);
}

static void config_path(char *out, size_t n, const char *file) {
  const char *cfg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
  char dir[480];
  if (cfg) snprintf(dir, sizeof dir, "%s/mathboard-overlay", cfg);
  else snprintf(dir, sizeof dir, "%s/.config/mathboard-overlay", home ? home : "/tmp");
  mkdir(dir, 0755);
  snprintf(out, n, "%s/%s", dir, file);
}

// Keep the whole menu on the board's screen, at its full height (so it can unfold where it is).
// The monitors, from XRandR (the whole screen as one, where that isn't available).
typedef struct { int x, y, w, h, primary; } Mon;
static Mon mons[16];
static int nmons;

// A window property of 32-bit items (longs in Xlib), or NULL; *n says how many.
static long *get_longs(Window w, Atom prop, Atom type, unsigned long *n) {
  Atom got; int format; unsigned long after; unsigned char *data = NULL;
  if (XGetWindowProperty(S.dpy, w, prop, 0, 4096, False, type, &got, &format, n, &after, &data) != Success || !data) return NULL;
  if (format != 32 || !*n) { XFree(data); return NULL; }
  return (long *)data;
}

// Each monitor less what panels, taskbars and docks keep for themselves (its work area), so the board leaves
// them showing and usable. GNOME lists each monitor's work area (_GTK_WORKAREAS_Dn); elsewhere (XFCE, MATE...)
// the panels say what they reserve along the screen's edges (_NET_WM_STRUT_PARTIAL, or _NET_WM_STRUT).
static void work_areas(void) {
  int rw = DisplayWidth(S.dpy, S.screen), rh = DisplayHeight(S.dpy, S.screen);
  int x0[16], y0[16], x1[16], y1[16];
  for (int i = 0; i < nmons; i++) { x0[i] = mons[i].x; y0[i] = mons[i].y; x1[i] = mons[i].x + mons[i].w; y1[i] = mons[i].y + mons[i].h; }
  unsigned long n = 0;
  long *desk = get_longs(S.root, XInternAtom(S.dpy, "_NET_CURRENT_DESKTOP", False), XA_CARDINAL, &n);
  char name[40];
  snprintf(name, sizeof name, "_GTK_WORKAREAS_D%ld", desk ? desk[0] : 0L);
  if (desk) XFree(desk);
  long *gtk = get_longs(S.root, XInternAtom(S.dpy, name, False), XA_CARDINAL, &n);
  if (gtk) { // per monitor: the work area that overlaps it most
    for (int i = 0; i < nmons; i++) {
      long best = 0;
      for (unsigned long k = 0; k + 3 < n; k += 4) {
        int ax = (int)fmax(mons[i].x, gtk[k]), ay = (int)fmax(mons[i].y, gtk[k + 1]);
        int bx = (int)fmin(mons[i].x + mons[i].w, gtk[k] + gtk[k + 2]), by = (int)fmin(mons[i].y + mons[i].h, gtk[k + 1] + gtk[k + 3]);
        long area = bx > ax && by > ay ? (long)(bx - ax) * (by - ay) : 0;
        if (area > best) { best = area; x0[i] = ax; y0[i] = ay; x1[i] = bx; y1[i] = by; }
      }
    }
    XFree(gtk);
  } else {
    long *clients = get_longs(S.root, XInternAtom(S.dpy, "_NET_CLIENT_LIST", False), XA_WINDOW, &n);
    Atom partial = XInternAtom(S.dpy, "_NET_WM_STRUT_PARTIAL", False), plain = XInternAtom(S.dpy, "_NET_WM_STRUT", False);
    for (unsigned long c = 0; clients && c < n; c++) {
      unsigned long k = 0;
      long *st = get_longs((Window)clients[c], partial, XA_CARDINAL, &k), full[12];
      if (!st || k < 12) {
        if (st) XFree(st);
        st = get_longs((Window)clients[c], plain, XA_CARDINAL, &k);
        if (!st || k < 4) { if (st) XFree(st); continue; }
        long f[12] = { st[0], st[1], st[2], st[3], 0, rh - 1, 0, rh - 1, 0, rw - 1, 0, rw - 1 };
        memcpy(full, f, sizeof f);
      } else memcpy(full, st, sizeof full);
      XFree(st);
      for (int i = 0; i < nmons; i++) { // each strut is measured from the edge of the whole screen
        int mx0 = mons[i].x, my0 = mons[i].y, mx1 = mons[i].x + mons[i].w, my1 = mons[i].y + mons[i].h;
        if (full[0] > mx0 && full[4] < my1 && full[5] >= my0) x0[i] = (int)fmax(x0[i], full[0]);
        if (rw - full[1] < mx1 && full[1] && full[6] < my1 && full[7] >= my0) x1[i] = (int)fmin(x1[i], rw - full[1]);
        if (full[2] > my0 && full[8] < mx1 && full[9] >= mx0) y0[i] = (int)fmax(y0[i], full[2]);
        if (rh - full[3] < my1 && full[3] && full[10] < mx1 && full[11] >= mx0) y1[i] = (int)fmin(y1[i], rh - full[3]);
      }
    }
    if (clients) XFree(clients);
  }
  for (int i = 0; i < nmons; i++) // a panel taking more than half a monitor is something odd: ignore it
    if (x1[i] - x0[i] >= mons[i].w / 2 && y1[i] - y0[i] >= mons[i].h / 2)
      mons[i] = (Mon){ x0[i], y0[i], x1[i] - x0[i], y1[i] - y0[i], mons[i].primary };
}
static void query_monitors(void) {
  int ev, err, major = 0, minor = 0, n = 0;
  nmons = 0;
  if (XRRQueryExtension(S.dpy, &ev, &err) && XRRQueryVersion(S.dpy, &major, &minor) && (major > 1 || minor >= 5)) {
    XRRMonitorInfo *info = XRRGetMonitors(S.dpy, S.root, True, &n);
    for (int i = 0; i < n && nmons < 16; i++)
      if (info[i].width > 0 && info[i].height > 0) mons[nmons++] = (Mon){ info[i].x, info[i].y, info[i].width, info[i].height, info[i].primary };
    if (info) XRRFreeMonitors(info);
  }
  if (!nmons) mons[nmons++] = (Mon){ 0, 0, DisplayWidth(S.dpy, S.screen), DisplayHeight(S.dpy, S.screen), 1 };
  work_areas();
}
// The monitor a point is on, or the nearest one.
static int monitor_at(int x, int y) {
  int best = 0;
  double bd = INFINITY;
  for (int i = 0; i < nmons; i++) {
    Mon *m = &mons[i];
    double dx = x < m->x ? m->x - x : x >= m->x + m->w ? x - (m->x + m->w - 1) : 0;
    double dy = y < m->y ? m->y - y : y >= m->y + m->h ? y - (m->y + m->h - 1) : 0;
    if (dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; best = i; }
  }
  return best;
}
static int primary_monitor(void) { for (int i = 0; i < nmons; i++) if (mons[i].primary) return i; return 0; }
static int board_monitor(void) { return monitor_at(S.win_x + S.W / 2, S.win_y + S.H / 2); }

// Keep the whole menu, at its full height (so it can unfold where it is), on the monitor its grip is over;
// it can be moved from one monitor to another, and it stops dead only at their outer edges.
static int place_menu(int x, int y, int *hit_x, int *hit_y) {
  Mon *m = &mons[monitor_at(x + BAR_W / 2, y + INSET + GRIP_H / 2)];
  int lx = m->x, ly = m->y, hx = m->x + m->w - BAR_W, hy = m->y + m->h - M.full_h;
  int cx = x < lx ? lx : x > hx ? hx : x, cy = y < ly ? ly : y > hy ? hy : y;
  if (hit_x) *hit_x = cx != x;
  if (hit_y) *hit_y = cy != y;
  if (cx != M.x || cy != M.y) { M.x = cx; M.y = cy; XMoveWindow(S.dpy, M.win, M.x - M.m, M.y - M.m); }
  return 0;
}

static void save_menu(void) {
  if (S.bench) return; // test drags don't move the real menu's place
  char path[600];
  config_path(path, sizeof path, SAVED_MENU);
  FILE *f = fopen(path, "w");
  if (f) { fprintf(f, "%d %d\n", M.x, M.y); fclose(f); }
}

static void load_menu(void) {
  char path[600];
  config_path(path, sizeof path, SAVED_MENU);
  Mon *p = &mons[primary_monitor()];
  int x = p->x + 12, y = p->y + 12;
  FILE *f = fopen(path, "r");
  if (f) { if (fscanf(f, "%d %d", &x, &y) != 2) { x = p->x + 12; y = p->y + 12; } fclose(f); }
  M.x = M.y = -100000;
  place_menu(x, y, NULL, NULL);
}

// Settings kept between runs, as Mathboard keeps them in its prefs: the tool, each pen's colour, thickness,
// stabiliser, nib angle and ends, the paper, the eraser, and the menu's size.
#define SAVED_SETTINGS "settings"
static const char *TOOL_NAMES[] = { "marker", "nib", "highlighter", "eraser" };

static void save_settings(void) {
  if (S.bench) return;
  char path[600], tmp[620];
  config_path(path, sizeof path, SAVED_SETTINGS);
  snprintf(tmp, sizeof tmp, "%s.new", path);
  FILE *f = fopen(tmp, "w");
  if (!f) return;
  fprintf(f, "tool=%s\npaper=%d\n", TOOL_NAMES[S.tool], S.paper);
  for (int i = 0; i < 3; i++) {
    const InkLook *l = &pens[i].look;
    fprintf(f, "%s-color=#%06x\n%s-size=%g\n%s-stabiliser=%g\n", TOOL_NAMES[i], (unsigned)pens[i].color, TOOL_NAMES[i], l->size, TOOL_NAMES[i], l->stabilizer);
    if (l->nib) fprintf(f, "%s-nib-angle=%g\n", TOOL_NAMES[i], l->nibAngle);
    if (i == MARKER) fprintf(f, "marker-sharp-ends=%d\n", l->taperStart > 0 || l->taperEnd > 0);
  }
  fprintf(f, "fill-shapes=%d\n", S.fill);
  fprintf(f, "highlighter-straight=%d\nshow-string=%d\neraser-size=%g\nerase-highlighter-only=%d\nmenu-size=%d\n",
          pens[HIGHLIGHTER].straight, S.show_string, S.eraser_r * 2, S.erase_hl_only, (int)lround(UI * 100));
  if (fclose(f) == 0) rename(tmp, path); // whole or not at all
  else remove(tmp);
}

static int parse_color(const char *s, uint32_t *out) {
  if (s[0] != '#' || strlen(s) != 7) return 0;
  uint32_t v = 0;
  for (int i = 1; i < 7; i++) {
    char c = s[i];
    int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (d < 0) return 0;
    v = v << 4 | (uint32_t)d;
  }
  *out = v;
  return 1;
}

// A number from lo to hi (in Mathboard's typed-in ranges), written plainly.
static int parse_number(const char *s, double lo, double hi, double *out) {
  char *end;
  double d = strtod(s, &end);
  if (end == s || *end || !(d >= lo && d <= hi)) return 0;
  *out = d;
  return 1;
}

// Reads what save_settings wrote; anything missing, unknown or malformed keeps its default.
static void load_settings(void) {
  char path[600], line[128];
  config_path(path, sizeof path, SAVED_SETTINGS);
  FILE *f = fopen(path, "r");
  if (!f) return;
  while (fgets(line, sizeof line, f)) {
    char *v = strchr(line, '=');
    if (!v) continue;
    *v++ = 0;
    v[strcspn(v, "\r\n")] = 0;
    if (!strcmp(line, "tool")) { for (int i = 0; i < 4; i++) if (!strcmp(v, TOOL_NAMES[i])) S.tool = i; }
    else if (!strcmp(line, "paper")) { if (!strcmp(v, "0") || !strcmp(v, "1")) S.paper = v[0] == '1'; }
    else if (!strcmp(line, "fill-shapes")) { if (!strcmp(v, "0") || !strcmp(v, "1")) S.fill = v[0] == '1'; }
    else if (!strcmp(line, "show-string")) { if (!strcmp(v, "0") || !strcmp(v, "1")) S.show_string = v[0] == '1'; }
    else if (!strcmp(line, "highlighter-straight")) { if (!strcmp(v, "0") || !strcmp(v, "1")) pens[HIGHLIGHTER].straight = v[0] == '1'; }
    else if (!strcmp(line, "erase-highlighter-only")) { if (!strcmp(v, "0") || !strcmp(v, "1")) S.erase_hl_only = v[0] == '1'; }
    else if (!strcmp(line, "marker-sharp-ends")) {
      if (!strcmp(v, "0")) pens[MARKER].look.taperStart = pens[MARKER].look.taperEnd = 0;
    } else if (!strcmp(line, "eraser-size")) { double d; if (parse_number(v, 2, 600, &d)) S.eraser_r = d / 2; } // Mathboard's range
    else if (!strcmp(line, "menu-size")) { double d; if (parse_number(v, 100, 200, &d)) UI = d / 100; }
    else for (int i = 0; i < 3; i++) {
      char key[40];
      uint32_t c;
      double d;
      InkLook *l = &pens[i].look;
      snprintf(key, sizeof key, "%s-color", TOOL_NAMES[i]);
      if (!strcmp(line, key) && parse_color(v, &c)) pens[i].color = c;
      snprintf(key, sizeof key, "%s-size", TOOL_NAMES[i]);
      if (!strcmp(line, key) && parse_number(v, 0.5, 400, &d)) l->size = d;
      snprintf(key, sizeof key, "%s-stabiliser", TOOL_NAMES[i]);
      if (!strcmp(line, key) && parse_number(v, 0, 300, &d)) l->stabilizer = d;
      snprintf(key, sizeof key, "%s-nib-angle", TOOL_NAMES[i]);
      if (!strcmp(line, key) && l->nib && parse_number(v, 0, 179, &d)) l->nibAngle = d;
    }
  }
  fclose(f);
}

// The board goes to the monitor the menu was put down on, with the ink as it was.
static void show_board(void);
static void set_states(void);
static void resize_to(int w, int h);
static void set_board_opacity(void);
static void move_board_to(int i) {
  Mon *m = &mons[i];
  int was = S.mapped;
  panel_close();
  if (was) { S.unmap_expected = 1; XUnmapWindow(S.dpy, S.win); XSync(S.dpy, False); S.mapped = 0; }
  S.win_x = m->x; S.win_y = m->y; // where it's going, so the menu doesn't move with it
  XMoveResizeWindow(S.dpy, S.win, m->x, m->y, m->w, m->h);
  resize_to(m->w, m->h);
  set_states();
  if (was && S.drawing) { show_board(); S.board_opacity = 1; set_board_opacity(); }
}

static void menu_settled(void) {
  save_menu();
  query_monitors(); // in case a monitor was plugged in or out
  int i = monitor_at(M.x + BAR_W / 2, M.y + INSET + GRIP_H / 2);
  if (i != board_monitor()) move_board_to(i);
}

// Throwing (a port of fling.js): whether a release was a throw, and how fast.
#define KEEP_MS 160
#define RECENT_MS 50
#define STILL_MS 45
#define BRAKING 0.5
#define MIN_SPEED 0.5
#define GLIDE_TAU_MS 250
#define STOP_SPEED 0.02
static void track(double x, double y, double t) {
  if (M.ntrack == 32) { memmove(M.track, M.track + 1, sizeof(M.track[0]) * 31); M.ntrack--; }
  M.track[M.ntrack].x = x; M.track[M.ntrack].y = y; M.track[M.ntrack].t = t; M.ntrack++;
  while (M.ntrack > 2 && t - M.track[0].t > KEEP_MS) { memmove(M.track, M.track + 1, sizeof(M.track[0]) * (M.ntrack - 1)); M.ntrack--; }
}
static int release_speed(double t, double *vx, double *vy) {
  if (!M.ntrack) return 0;
  __typeof__(M.track[0]) last = M.track[M.ntrack - 1];
  if (t - last.t > STILL_MS) return 0;
  int i = M.ntrack - 1;
  while (i > 0 && last.t - M.track[i - 1].t <= RECENT_MS) i--;
  if (i == M.ntrack - 1) i = i > 0 ? i - 1 : 0;
  double dt = last.t - M.track[i].t;
  if (dt < 8) return 0;
  *vx = (last.x - M.track[i].x) / dt; *vy = (last.y - M.track[i].y) / dt;
  double speed = hypot(*vx, *vy), peak = 0;
  if (speed < MIN_SPEED) return 0;
  for (int a = 0, b = 0; b < M.ntrack; b++) {
    while (M.track[b].t - M.track[a].t > RECENT_MS) a++;
    if (M.track[b].t > M.track[a].t) peak = fmax(peak, hypot(M.track[b].x - M.track[a].x, M.track[b].y - M.track[a].y) / (M.track[b].t - M.track[a].t));
  }
  return speed >= BRAKING * peak;
}

static void glide_step(double now) {
  double dt = fmax(0, fmin(32, now - M.glide_t)), decay = exp(-dt / GLIDE_TAU_MS);
  M.glide_t = now;
  M.glide_dx += M.vx * dt; M.glide_dy += M.vy * dt;
  int hx, hy;
  place_menu((int)lround(M.glide_ox + M.glide_dx), (int)lround(M.glide_oy + M.glide_dy), &hx, &hy);
  if (hx) M.vx = 0; // stops dead at the edge
  if (hy) M.vy = 0;
  M.vx *= decay; M.vy *= decay;
  if (hypot(M.vx, M.vy) < STOP_SPEED) { M.gliding = 0; menu_settled(); }
}

// ---- Drawing on and off ----

static void set_board_opacity(void) {
  if (!S.compositor) return;
  if (S.board_opacity >= 0.999) { XDeleteProperty(S.dpy, S.win, S.a_opacity); return; }
  unsigned long v = (unsigned long)(fmax(0, S.board_opacity) * 0xffffffffu);
  XChangeProperty(S.dpy, S.win, S.a_opacity, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&v, 1);
}

// Above other windows, over its monitor's work area (not full screen, which would cover the taskbar), not in the
// taskbar, exactly where and as big as we put it. Set before each map: window managers drop it when a window is
// hidden.
static void set_states(void) {
  Atom states[] = { XInternAtom(S.dpy, "_NET_WM_STATE_ABOVE", False),
                    XInternAtom(S.dpy, "_NET_WM_STATE_SKIP_TASKBAR", False), XInternAtom(S.dpy, "_NET_WM_STATE_SKIP_PAGER", False) };
  XChangeProperty(S.dpy, S.win, XInternAtom(S.dpy, "_NET_WM_STATE", False), XA_ATOM, 32, PropModeReplace, (unsigned char *)states, 3);
  XSizeHints *h = XAllocSizeHints();
  if (h) {
    h->flags = USPosition | USSize | PMinSize | PMaxSize;
    h->x = S.win_x; h->y = S.win_y; h->width = h->min_width = h->max_width = S.W; h->height = h->min_height = h->max_height = S.H;
    XSetWMNormalHints(S.dpy, S.win, h);
    XFree(h);
  }
}

static void grab_backdrop(void) {
  // Without a compositor the board can't be see-through, so it shows a picture of the screen instead.
  if (S.compositor) return;
  XImage *im = XGetImage(S.dpy, S.root, S.win_x, S.win_y, S.W, S.H, AllPlanes, ZPixmap);
  if (!im) { // some servers won't show the screen (XWayland): draw on a blank page instead of black
    for (size_t i = 0; i < (size_t)S.W * S.H; i++) S.bg[i] = 0xff000000u | PAPER;
    S.backdrop_failed = 1;
    return;
  }
  for (int y = 0; y < S.H; y++) for (int x = 0; x < S.W; x++) S.bg[(size_t)y * S.W + x] = 0xff000000u | (XGetPixel(im, x, y) & 0xffffff);
  XDestroyImage(im);
}

static void hide_board(void) {
  if (S.drawing) return; // turned back on meanwhile
  if (S.mapped || !S.unmap_expected) { S.unmap_expected = 1; XUnmapWindow(S.dpy, S.win); }
  XSetInputFocus(S.dpy, PointerRoot, RevertToPointerRoot, CurrentTime); // typing goes to the apps again
  animate(&M.extras_a, 1, 160, 0, EASE_OUT, NULL);
}

static void show_board(void) {
  if (!S.compositor) { // the picture of the screen, without the menu in it
    XUnmapWindow(S.dpy, M.win); XSync(S.dpy, False);
    grab_backdrop();
    XMapRaised(S.dpy, M.win);
  }
  S.board_opacity = S.compositor ? 0 : 1;
  set_board_opacity();
  set_states();
  XMapRaised(S.dpy, S.win);
  XRaiseWindow(S.dpy, M.win);
  mark(full_rect());
}

// Stopping drawing folds the menu to its pens while the ink fades, then hides the board; starting
// again unfolds it while the ink fades back in (Mathboard's foldScreen and unfoldScreen).
static void set_drawing(int on) {
  if (on == S.drawing) return;
  settle();
  set_hover(-1); // the rows change under the pointer
  if (!on) panel_close();
  S.drawing = on;
  if (on) {
    if (!S.mapped) show_board();
    else XSetInputFocus(S.dpy, S.win, RevertToParent, CurrentTime);
    stop_anim(&M.extras_a); M.extras_a = 0;
    animate(&S.board_opacity, 1, 220, 0, EASE_OUT, NULL);
    animate(&M.fold, 0, 280, 0, EASE_OUT, NULL);
    animate(&M.rows_a, 1, 200, 60, EASE_OUT, NULL);
  } else {
    animate(&S.board_opacity, S.compositor ? 0 : 1, 180, 0, EASE_IN_CSS, NULL);
    animate(&M.rows_a, 0, 140, 0, EASE_IN, NULL);
    animate(&M.fold, 1, 220, 0, EASE_IN, hide_board);
  }
}

static void panel_follow(int tool);

static void pick_tool(int tool) {
  settle();
  panel_follow(tool);
  if (tool != S.tool) {
    animate(&M.sel_x, col_x(row_col(R_MARKER + tool)), 220, 0, EASE_OUT, NULL);
    animate(&M.sel_y, M.row_y[R_MARKER + tool], 220, 0, EASE_OUT, NULL);
  }
  S.tool = tool;
  if (!S.drawing) { M.sel_x = col_x(row_col(R_MARKER + tool)); M.sel_y = M.row_y[R_MARKER + tool]; stop_anim(&M.sel_x); stop_anim(&M.sel_y); set_drawing(1); }
  XDefineCursor(S.dpy, S.win, tool == ERASER ? S.cur_erase : S.cur_draw);
  render_icons();
  save_settings();
}

static void undo(void) { settle(); if (S.nops - S.undone > 0) { apply_op(&S.ops[S.nops - ++S.undone], 0); render_icons(); } }
static void redo(void) { settle(); if (S.undone > 0) { apply_op(&S.ops[S.nops - S.undone--], 1); render_icons(); } }

static void clear_now(void) {
  int *ids = malloc(sizeof(int) * (S.nstrokes + 1)), n = 0;
  for (int i = 0; i < S.nstrokes; i++) if (S.strokes[i].alive) { S.strokes[i].alive = 0; ids[n++] = i; }
  S.clearing = 0;
  if (!n) { free(ids); return; }
  push_op(ids, n, 0);
  redraw_region(full_rect());
  render_icons();
  if (S.compositor) { S.board_opacity = 1; set_board_opacity(); }
}

// Clearing fades the drawing out first, so it reads as cleared rather than lost; Ctrl+Z still brings it back.
static void clear_all(void) {
  settle();
  int any = 0;
  for (int i = 0; i < S.nstrokes && !any; i++) any = S.strokes[i].alive;
  if (!any || S.clearing) return;
  S.clearing = 1;
  if (S.compositor) animate(&S.board_opacity, 0, 180, 0, EASE_IN_CSS, clear_now);
  else clear_now();
}

// Fill shapes (S): closed snapped shapes are filled at FILL_ALPHA of their colour from now on.
static void set_fill(int on) { S.fill = on; render_icons(); save_settings(); }

static void press_row(int r) {
  if (r >= R_MARKER && r <= R_ERASER) pick_tool(r - R_MARKER);
  else if (r >= R_C0 && r <= R_C3 && S.tool < 3) { pens[S.tool].color = pens[S.tool].colors[r - R_C0]; render_icons(); save_settings(); }
  else if (r == R_UNDO) undo();
  else if (r == R_REDO) redo();
  else if (r == R_PAPER) { S.paper = !S.paper; render_icons(); mark(full_rect()); save_settings(); }
  else if (r == R_CLEAR) clear_all();
  else if (r == R_SETTINGS) panel_toggle(S.tool, R_SETTINGS);
  else if (r == R_FILL) set_fill(!S.fill);
  else if (r == R_HIDE) set_drawing(0);
  else if (r == R_CLOSE) S.running = 0;
}

static void menu_press(double wx, double wy, double rx, double ry, double t, int touch, long id, int button) {
  settle();
  int r = menu_row_at(wx, wy);
  if (r < 0) return;
  int full = S.drawing && M.fold < 0.5;
  if (is_pen(r) && full && (button == 3 || (button == 1 && r - R_MARKER == S.tool))) {
    // a pen's settings: right-click it, or click it again once it's chosen (as in Mathboard)
    int tool = r - R_MARKER, open_here = panel_is_open() && P.tool == tool;
    if (tool != S.tool) pick_tool(tool);
    if (open_here) panel_close();
    else if (!(panel_is_open() && P.tool == tool)) panel_toggle(tool, r);
    else { P.anchor = r; panel_place(); }
    return;
  }
  if (button != 1) return;
  if (r == R_GRIP) {
    panel_close();
    M.gliding = 0;
    M.dragging = 1; M.drag_touch = touch; M.drag_id = id;
    M.drag_sx = rx; M.drag_sy = ry; M.drag_mx = M.x; M.drag_my = M.y;
    M.ntrack = 0; track(rx, ry, t);
    return;
  }
  press_row(r);
}

static void menu_drag(double rx, double ry, double t) {
  place_menu((int)lround(M.drag_mx + rx - M.drag_sx), (int)lround(M.drag_my + ry - M.drag_sy), NULL, NULL);
  track(rx, ry, t);
}

static void menu_release(double t) {
  M.dragging = 0;
  double vx, vy;
  if (release_speed(t, &vx, &vy)) {
    M.vx = vx; M.vy = vy; M.gliding = 1; M.glide_t = now_ms();
    M.glide_ox = M.x; M.glide_oy = M.y; M.glide_dx = M.glide_dy = 0;
  } else {
    menu_settled();
  }
}

// ---- The settings panel (declared with the menu) ----

static void save_settings(void);
static void set_board_opacity(void);
static void set_ui_scale(double s);

static double *slider_value(int key) {
  return key == SL_ERASER ? &S.eraser_r : key == SL_SIZE ? &pens[P.tool].look.size : key == SL_STAB ? &pens[P.tool].look.stabilizer : &pens[P.tool].look.nibAngle;
}
static int check_on(int key) {
  return key == CK_SHARP ? pens[MARKER].look.taperStart > 0 || pens[MARKER].look.taperEnd > 0
       : key == CK_STRING ? S.show_string : key == CK_STRAIGHT ? pens[HIGHLIGHTER].straight : S.erase_hl_only;
}

static void add_widget(int kind, int key, double x, double y, double w, double h) { if (P.n < 16) P.w[P.n++] = (Widget){ kind, key, x, y, w, h }; }

// Lays out the panel for P.tool (renderPenPanel): what shows depends on the pen.
static void panel_layout(void) {
  int t = P.tool, pen = t < ERASER;
  P.n = 0; P.nlines = 0;
  double y = 13 + 40; // the border and padding, then the heading (icon and name), with its line under it
  P.lines[P.nlines++] = -(y - 1);
  y += 6;
  if (pen) { // thickness presets (.thickness)
    for (int i = 0; i < 3; i++) add_widget(W_THICK, i, 15 + i * (260 + 6) / 3.0, y + 6, (260 - 12) / 3.0, 36);
    y += 44;
  }
  int sliders[3], ns = 0;
  if (pen) { sliders[ns++] = SL_SIZE; sliders[ns++] = SL_STAB; if (pens[t].look.nib) sliders[ns++] = SL_NIB; }
  else sliders[ns++] = SL_ERASER;
  for (int i = 0; i < ns; i++) { add_widget(W_SLIDER, sliders[i], 15, y + 29.1, 260, 18); y += 54.4; }
  int checks[3], nc = 0;
  if (t == MARKER) checks[nc++] = CK_SHARP;
  if (pen) checks[nc++] = CK_STRING;
  if (t == HIGHLIGHTER) checks[nc++] = CK_STRAIGHT;
  if (!pen) checks[nc++] = CK_ERASE_HL;
  for (int i = 0; i < nc; i++) { P.lines[P.nlines++] = y; add_widget(W_CHECK, checks[i], 15, y + 1, 260, 36.2); y += 37.2; }
  P.lines[P.nlines++] = y; // the menu's size: a label, then the sizes as buttons
  for (int i = 0; i < 4; i++) add_widget(W_SIZE, i, 87 + i * 48, y + 5, 44, 28);
  y += 38;
  y += 6; // .panel-foot
  P.lines[P.nlines++] = -y;
  char *label = t < ERASER ? "Reset this pen" : "Reset the eraser";
  add_widget(W_RESET, 0, 7, y + 9, text_draw(NULL, label, 0, 0, 0, 13 * UI, 0, (Rect){ 0 }) / UI + 16, 30.2);
  P.h = y + 9 + 30.2 + 10 + 1;
}

// A CSS-px rectangle in window pixels.
static Rect panel_rect(double x, double y, double w, double h) {
  return (Rect){ P.m + (int)lround(x * UI), P.m + (int)lround(y * UI), P.m + (int)lround((x + w) * UI), P.m + (int)lround((y + h) * UI) };
}
static void panel_fill(Rect clip, uint32_t color, unsigned alpha) {
  Rect r = rect_meet(clip, (Rect){ 0, 0, P.ww, P.wh });
  for (int y = r.y0; y < r.y1; y++) for (int x = r.x0; x < r.x1; x++) {
    size_t i = (size_t)y * P.ww + x;
    if (P.cov.px[i]) { P.px[i] = over(premul(color, P.cov.px[i] * alpha / 255), P.px[i]); P.cov.px[i] = 0; }
  }
}
static void panel_roundrect(double x, double y, double w, double h, double r, uint32_t color, unsigned alpha) {
  Rect c = panel_rect(x - 1, y - 1, w + 2, h + 2);
  mask_roundrect(&P.cov, (float)(P.m + x * UI), (float)(P.m + y * UI), (float)(P.m + (x + w) * UI), (float)(P.m + (y + h) * UI), (float)(r * UI), c);
  panel_fill(c, color, alpha);
}
static void panel_disc(double cx, double cy, double r, uint32_t color, unsigned alpha) {
  Rect c = panel_rect(cx - r - 2, cy - r - 2, 2 * r + 4, 2 * r + 4);
  mask_disc(&P.cov, (float)(P.m + cx * UI), (float)(P.m + cy * UI), (float)(r * UI), c);
  panel_fill(c, color, alpha);
}
// Text in a line box h tall at (x, y); align 0: from x, 1: ending at x, 2: centred on x. Returns its width (CSS px).
static double panel_text(const char *s, double x, double y, double h, double size, int bold, int align, uint32_t color) {
  double w = text_draw(NULL, s, 0, 0, 0, (float)(size * UI), bold, (Rect){ 0 }) / UI;
  double x0 = align == 1 ? x - w : align == 2 ? x - w / 2 : x;
  Rect c = panel_rect(x0 - 2, y - 2, w + 4, h + 4);
  text_draw(&P.cov, s, (float)(P.m + x0 * UI), (float)(P.m + y * UI), (float)(h * UI), (float)(size * UI), bold, c);
  panel_fill(c, color, 255);
  return w;
}
static void panel_hline(double y, double x0, double x1) { // a 1px line, as a border would be
  Rect r = panel_rect(x0, y, x1 - x0, 1);
  if (r.y1 <= r.y0) r.y1 = r.y0 + 1;
  for (int yy = r.y0; yy < r.y1; yy++) for (int x = r.x0; x < r.x1; x++) P.px[(size_t)yy * P.ww + x] = over(premul(INK, LINE_A), P.px[(size_t)yy * P.ww + x]);
}

// The panel and its shadow (--panel-shadow: 0 2px 6px .05, 0 12px 32px .09), drawn once per layout.
static void panel_render_bg(void) {
  size_t n = (size_t)P.ww * P.wh;
  free(P.bg);
  P.bg = xalloc(n * 4);
  Rect all = { 0, 0, P.ww, P.wh };
  float x0 = P.m, y0 = P.m, x1 = P.m + PANEL_W * UI, y1 = P.m + P.h * UI, r = 12 * UI;
  if (P.m) {
    float *near = xalloc(n * sizeof(float)), *far = xalloc(n * sizeof(float));
    mask_roundrect(&P.cov, x0, y0 + 2 * UI, x1, y1 + 2 * UI, r, all);
    for (size_t i = 0; i < n; i++) { near[i] = P.cov.px[i] / 255.0f; P.cov.px[i] = 0; }
    mask_roundrect(&P.cov, x0, y0 + 12 * UI, x1, y1 + 12 * UI, r, all);
    for (size_t i = 0; i < n; i++) { far[i] = P.cov.px[i] / 255.0f; P.cov.px[i] = 0; }
    blur(near, P.ww, P.wh, 3 * UI); blur(far, P.ww, P.wh, 16 * UI);
    for (size_t i = 0; i < n; i++) {
      float a = 0.05f * near[i], b = 0.09f * far[i];
      P.bg[i] = premul(INK, (unsigned)lroundf(fminf(1, a + b * (1 - a)) * 255));
    }
    free(near); free(far);
  }
  uint32_t *keep = P.px;
  P.px = P.bg; // draw the body into bg
  mask_roundrect(&P.cov, x0, y0, x1, y1, r, all); panel_fill(all, SURFACE, 255);
  { // the 1px border: the outline less the inside
    for (size_t i = 0; i < n; i++) P.cov.px[i] = 0;
    mask_roundrect(&P.cov, x0, y0, x1, y1, r, all);
    Cover inner = { xalloc(n), P.ww, P.wh };
    mask_roundrect(&inner, x0 + UI, y0 + UI, x1 - UI, y1 - UI, r - UI, all);
    for (size_t i = 0; i < n; i++) P.cov.px[i] = P.cov.px[i] > inner.px[i] ? P.cov.px[i] - inner.px[i] : 0;
    free(inner.px);
    panel_fill(all, INK, LINE_A);
  }
  P.px = keep;
}

static void panel_paint(void) {
  if (!P.win || !P.ww) return;
  memcpy(P.px, P.bg, (size_t)P.ww * P.wh * 4);
  int t = P.tool;
  // heading: the tool's icon in a tinted square, in its colour (.panel-icon), and its name
  static const char *ICONS[] = { "pen", "pen-tool", "highlighter", "eraser" };
  panel_roundrect(15, 13, 28, 28, 8, INK, PHOVER_A);
  Rect ic = panel_rect(17, 15, 24, 24);
  icon_stroke(&P.cov, ICONS[t], P.m + 21 * (float)UI, P.m + 19 * (float)UI, 16 * (float)UI, 2, ic);
  panel_fill(ic, t < ERASER ? pens[t].color : TEXT, 255);
  panel_text(TOOL_TITLES[t], 52, 13 + (28 - 19.6) / 2, 19.6, 14, 1, 0, TEXT);
  for (int i = 0; i < P.nlines; i++) panel_hline(fabs(P.lines[i]), P.lines[i] < 0 ? 1 : 15, P.lines[i] < 0 ? PANEL_W - 1 : 275);
  for (int i = 0; i < P.n; i++) {
    Widget *w = &P.w[i];
    int hov = i == P.hovered;
    if (w->kind == W_THICK) { // a dot as big as the thickness, compared to the thickest (renderThickness)
      double size = THICKNESS[t][w->key], d = lround(4 + 14 * size / THICKNESS[t][2]);
      int on = pens[t].look.size == size;
      if (on) {
        panel_roundrect(w->x, w->y, w->w, w->h, 8, INK, SELECTED_A);
        panel_roundrect(w->x, w->y, w->w, w->h, 8, TEXT, 255); // inset 1.5px ring: the outline, then the inside again
        panel_roundrect(w->x + 1.5, w->y + 1.5, w->w - 3, w->h - 3, 6.5, SURFACE, 255);
        panel_roundrect(w->x + 1.5, w->y + 1.5, w->w - 3, w->h - 3, 6.5, INK, SELECTED_A);
      } else if (hov) panel_roundrect(w->x, w->y, w->w, w->h, 8, INK, PHOVER_A);
      panel_disc(w->x + w->w / 2, w->y + w->h / 2, d / 2, pens[t].hl ? pens[t].color : TEXT, 255);
    } else if (w->kind == W_SLIDER) {
      double v = *slider_value(w->key), shown = w->key == SL_ERASER ? v * 2 : v;
      double f = fmin(1, fmax(0, (v - SLIDER[w->key].min) / (SLIDER[w->key].max - SLIDER[w->key].min)));
      char value[32];
      snprintf(value, sizeof value, "%g%s", shown, SLIDER[w->key].unit);
      panel_text(SLIDER[w->key].label, 15, w->y - 21.9, 18.2, 13, 0, 0, TEXT);
      panel_text(value, 275, w->y - 21.9, 18.2, 13, 0, 1, MUTED);
      double cy = w->y + 9, cx = w->x + 8 + f * (w->w - 16), r = P.dragging == i ? 8 * 1.12 : 8;
      panel_roundrect(w->x, cy - 2, w->w, 4, 2, INK, TRACK_A); // the track, filled up to the value
      if (f > 0) panel_roundrect(w->x, cy - 2, f * w->w, 4, 2, TEXT, 255);
      panel_disc(cx, cy + 1, r + 0.5, 0, 40); // the thumb: a ring on white, with a soft shadow
      panel_disc(cx, cy, r, TEXT, 255);
      panel_disc(cx, cy, r - 2, SURFACE, 255);
    } else if (w->kind == W_CHECK) { // a label, and a switch on the right
      int on = check_on(w->key);
      panel_text(CHECK_LABEL[w->key], 15, w->y + 9, 18.2, 13, 0, 0, TEXT);
      double sx = 245, sy = w->y + 9.1;
      panel_roundrect(sx, sy, 30, 18, 9, on ? TEXT : INK, on ? 255 : TRACK_A);
      double kx = sx + 2 + (on ? 12 : 0) + 7;
      panel_disc(kx, sy + 9 + 1, 7.3, 0, 40);
      panel_disc(kx, sy + 9, 7, SURFACE, 255);
    } else if (w->kind == W_SIZE) {
      if (w->key == 0) panel_text("Menu size", 15, w->y - 4 + 9, 18.2, 13, 0, 0, TEXT);
      int on = lround(UI * 100) == MENU_SIZES[w->key];
      if (on) {
        panel_roundrect(w->x, w->y, w->w, w->h, 8, TEXT, 255);
        panel_roundrect(w->x + 1.5, w->y + 1.5, w->w - 3, w->h - 3, 6.5, SURFACE, 255);
        panel_roundrect(w->x + 1.5, w->y + 1.5, w->w - 3, w->h - 3, 6.5, INK, SELECTED_A);
      } else if (hov) panel_roundrect(w->x, w->y, w->w, w->h, 8, INK, PHOVER_A);
      char label[8];
      snprintf(label, sizeof label, "%d%%", MENU_SIZES[w->key]);
      panel_text(label, w->x + w->w / 2, w->y + (w->h - 18.2) / 2, 18.2, 13, 0, 2, TEXT);
    } else if (w->kind == W_RESET) {
      if (hov) panel_roundrect(w->x, w->y, w->w, w->h, 8, INK, PHOVER_A);
      panel_text(t < ERASER ? "Reset this pen" : "Reset the eraser", w->x + 8, w->y + 6, 18.2, 13, 0, 0, TEXT);
    }
  }
  XPutImage(S.dpy, P.win, S.gc, P.img, 0, 0, 0, 0, P.ww, P.wh);
  P.dirty = 0;
}

// Beside the menu, on the menu's monitor: to its right if there's room, else to its left; level with the button
// it was opened from, moved up to stay on screen. While opening it slides out from the menu by 8px.
static void panel_place(void) {
  Mon *mon = &mons[monitor_at(M.x + BAR_W / 2, M.y + INSET)];
  int w = (int)lround(PANEL_W * UI), h = (int)lround(P.h * UI), gap = px(8);
  int right = M.x + BAR_W + gap;
  P.side = right + w <= mon->x + mon->w - gap ? 1 : -1;
  int x = P.side > 0 ? right : M.x - gap - w;
  if (x < mon->x + gap) x = mon->x + gap;
  int y = M.y + M.row_y[P.anchor];
  if (y > mon->y + mon->h - gap - h) y = mon->y + mon->h - gap - h;
  if (y < mon->y + gap) y = mon->y + gap;
  x += (int)lround(-P.side * 8 * UI * (1 - P.shown));
  XMoveWindow(S.dpy, P.win, x - P.m, y - P.m);
  if (S.compositor) {
    unsigned long v = (unsigned long)(fmax(0, fmin(1, P.shown)) * 0xffffffffu);
    XChangeProperty(S.dpy, P.win, S.a_opacity, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&v, 1);
  }
}

static void panel_hidden(void) { if (!P.open && P.win) XUnmapWindow(S.dpy, P.win); }

static void panel_close(void) {
  if (!P.open) return;
  P.open = 0; P.dragging = -1; P.hovered = -1;
  save_settings();
  animate(&P.shown, 0, 120, 0, EASE_IN_CSS, panel_hidden);
  render_icons(); M.dirty = 1; // the settings button isn't lit any more
}

// (Re)builds the panel's window and buffers for its layout.
static void panel_build(void) {
  panel_layout();
  int ww = (int)lround(PANEL_W * UI) + 2 * P.m, wh = (int)lround(P.h * UI) + 2 * P.m;
  if (ww != P.ww || wh != P.wh) {
    if (P.img) { P.img->data = NULL; XDestroyImage(P.img); }
    free(P.px); free(P.cov.px);
    P.ww = ww; P.wh = wh;
    P.px = xalloc((size_t)ww * wh * 4);
    P.cov = (Cover){ xalloc((size_t)ww * wh), ww, wh };
    P.img = XCreateImage(S.dpy, S.visual, S.depth, ZPixmap, 0, (char *)P.px, ww, wh, 32, 0);
    XResizeWindow(S.dpy, P.win, ww, wh);
  }
  panel_render_bg();
  // clicks only land on the panel; without a compositor the window is cut to it
  XRectangle in = { (short)P.m, (short)P.m, (unsigned short)lround(PANEL_W * UI), (unsigned short)lround(P.h * UI) };
  XShapeCombineRectangles(S.dpy, P.win, ShapeInput, 0, 0, &in, 1, ShapeSet, Unsorted);
  if (!S.argb) XShapeCombineRectangles(S.dpy, P.win, ShapeBounding, 0, 0, &in, 1, ShapeSet, Unsorted);
  P.dirty = 1;
}

static void select_input(Window w);
static void make_panel_window(void) {
  XSetWindowAttributes wa = { 0 };
  wa.colormap = S.cmap; wa.border_pixel = 0; wa.background_pixel = 0;
  wa.override_redirect = True;
  wa.event_mask = ExposureMask | VisibilityChangeMask;
  P.m = S.argb ? px(PANEL_SHADOW) : 0;
  P.win = XCreateWindow(S.dpy, S.root, 0, 0, 1, 1, 0, S.depth, InputOutput, S.visual,
                        CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect | CWEventMask, &wa);
  XStoreName(S.dpy, P.win, "Mathboard Overlay settings");
  XDefineCursor(S.dpy, P.win, XCreateFontCursor(S.dpy, XC_left_ptr));
  select_input(P.win);
}

// Opens the settings for `tool`, beside menu row `anchor`; again for the same tool, closes them (toggleSettings).
static void panel_toggle(int tool, int anchor) {
  if (P.open && P.tool == tool) { panel_close(); return; }
  if (!P.win) make_panel_window();
  int was = P.open;
  P.open = 1; P.tool = tool; P.anchor = anchor; P.hovered = -1; P.dragging = -1;
  panel_build();
  if (!was) { P.shown = S.compositor ? 0 : 1; stop_anim(&P.shown); }
  panel_place();
  XMapRaised(S.dpy, P.win);
  XRaiseWindow(S.dpy, M.win);
  panel_paint();
  if (!was && S.compositor) animate(&P.shown, 1, 180, 0, EASE_OUT, NULL);
  render_icons(); M.dirty = 1;
}

// The panel for another tool while it's open (selectTool: the pen's settings follow the pen; not the eraser's).
static void panel_follow(int tool) {
  if (!P.open || P.tool == tool) return;
  if (tool < ERASER && P.tool < ERASER) panel_toggle(tool, R_MARKER + tool);
  else panel_close();
}

static void set_slider(Widget *w, double x) {
  double f = fmin(1, fmax(0, (x - (w->x + 8)) / (w->w - 16)));
  double lo = SLIDER[w->key].min, hi = SLIDER[w->key].max, st = SLIDER[w->key].step;
  double v = lo + floor(f * (hi - lo) / st + 0.5) * st, *at = slider_value(w->key);
  if (v == *at) return;
  *at = v;
  if (w->key == SL_NIB) S.reshape |= 1 << P.tool; // the pen's strokes take the new angle
  P.dirty = 1;
}

static int panel_widget_at(double wx, double wy) {
  double x = (wx - P.m) / UI, y = (wy - P.m) / UI;
  for (int i = 0; i < P.n; i++) {
    Widget *w = &P.w[i];
    double pad = w->kind == W_SLIDER ? 4 : 0; // a slider is easier to catch than its 18px
    if (x >= w->x && x < w->x + w->w && y >= w->y - pad && y < w->y + w->h + pad) return i;
  }
  return -1;
}

static void panel_press(double wx, double wy) {
  int i = panel_widget_at(wx, wy);
  if (i < 0) return;
  Widget *w = &P.w[i];
  int t = P.tool;
  if (w->kind == W_THICK) pens[t].look.size = THICKNESS[t][w->key];
  else if (w->kind == W_SLIDER) { P.dragging = i; set_slider(w, (wx - P.m) / UI); }
  else if (w->kind == W_CHECK) {
    if (w->key == CK_SHARP) { // tapered ends, as the marker has by default (or SHARP_ENDS)
      InkLook *l = &pens[MARKER].look, *d = &pen_defaults[MARKER].look;
      int on = !check_on(CK_SHARP);
      l->taperStart = on ? (d->taperStart ? d->taperStart : SHARP_ENDS) : 0;
      l->taperEnd = on ? (d->taperEnd ? d->taperEnd : SHARP_ENDS) : 0;
      S.reshape |= 1 << MARKER;
    } else if (w->key == CK_STRING) S.show_string = !S.show_string;
    else if (w->key == CK_STRAIGHT) pens[HIGHLIGHTER].straight = !pens[HIGHLIGHTER].straight;
    else S.erase_hl_only = !S.erase_hl_only;
  } else if (w->kind == W_SIZE) { set_ui_scale(MENU_SIZES[w->key] / 100.0); return; }
  else if (w->kind == W_RESET) {
    if (t == ERASER) { S.eraser_r = ERASER_RADIUS; S.erase_hl_only = 0; }
    else { pens[t] = pen_defaults[t]; S.reshape |= 1 << t; render_icons(); }
  }
  P.dirty = 1;
  if (P.dragging < 0) save_settings();
}

static void panel_motion(double wx, double wy) {
  if (P.dragging >= 0) { set_slider(&P.w[P.dragging], (wx - P.m) / UI); return; }
  int i = panel_widget_at(wx, wy);
  if (i >= 0 && (P.w[i].kind == W_SLIDER || P.w[i].kind == W_CHECK)) i = -1; // these don't light up
  if (i != P.hovered) { P.hovered = i; P.dirty = 1; }
}

static void panel_release(void) {
  if (P.dragging < 0) return;
  P.dragging = -1; P.dirty = 1;
  save_settings();
}

// A pen's nib angle or ends changed: its strokes are drawn again with them, as Mathboard does (reshapePen); each
// keeps its own thickness. At most once a frame, however fast a slider is dragged.
static void apply_reshape(void) {
  if (!S.reshape) return;
  Rect r = { 0, 0, 0, 0 };
  for (int i = 0; i < S.nstrokes; i++) {
    Stroke *st = &S.strokes[i];
    if (st->shape || !(S.reshape >> st->pen & 1)) continue;
    if (st->alive) r = rect_union(r, st->box);
    double size = st->look.size;
    st->look = pens[st->pen].look;
    st->look.size = size;
    st->box = ink_bounds(st->pts.p, st->pts.n, &st->look);
    if (st->alive) r = rect_union(r, st->box);
  }
  S.reshape = 0;
  redraw_region(r);
}

// ---- Windows ----

static int shm_error;
// An X error shouldn't end a lesson: note it and carry on.
static int on_error(Display *d, XErrorEvent *e) {
  char text[128];
  XGetErrorText(d, e->error_code, text, sizeof text);
  if (getenv("MATHBOARD_DEBUG")) note("X error: %s (request %d)\n", text, e->request_code);
  shm_error = 1;
  return 0;
}

static void make_image(void) {
  S.use_shm = XShmQueryExtension(S.dpy) && !getenv("MATHBOARD_NO_SHM");
  if (S.use_shm) {
    S.img = XShmCreateImage(S.dpy, S.visual, S.depth, ZPixmap, NULL, &S.shm, S.W, S.H);
    S.shm.shmid = S.img ? shmget(IPC_PRIVATE, (size_t)S.img->bytes_per_line * S.H, IPC_CREAT | 0600) : -1;
    if (S.shm.shmid >= 0) {
      S.shm.shmaddr = S.img->data = shmat(S.shm.shmid, NULL, 0);
      S.shm.readOnly = False;
      shm_error = 0;
      XShmAttach(S.dpy, &S.shm);
      XSync(S.dpy, False);
      shmctl(S.shm.shmid, IPC_RMID, NULL); // freed once both sides let go
      if (shm_error) { shmdt(S.shm.shmaddr); S.img->data = NULL; XDestroyImage(S.img); S.use_shm = 0; }
    } else {
      if (S.img) XDestroyImage(S.img);
      S.use_shm = 0;
    }
    S.shm_event = XShmGetEventBase(S.dpy) + ShmCompletion;
  }
  if (!S.use_shm) S.img = XCreateImage(S.dpy, S.visual, S.depth, ZPixmap, 0, xalloc((size_t)S.W * S.H * 4), S.W, S.H, 32, 0);
  S.fb = (uint32_t *)S.img->data;
}

static void make_buffers(void) {
  size_t n = (size_t)S.W * S.H;
  S.ink = xalloc(n * 4); S.hl = xalloc(n * 4);
  S.bg = S.compositor ? NULL : xalloc(n * 4);
  S.live = (Cover){ xalloc(n), S.W, S.H }; S.tip = (Cover){ xalloc(n), S.W, S.H }; S.fx = (Cover){ xalloc(n), S.W, S.H };
  S.fps_box = (Rect){ S.W - 200, 8, S.W - 8, 32 };
}

static int has_compositor(void) {
  char name[32];
  snprintf(name, sizeof name, "_NET_WM_CM_S%d", S.screen);
  return XGetSelectionOwner(S.dpy, XInternAtom(S.dpy, name, False)) != None;
}

static void find_eraser_devices(void) {
  int n;
  XIDeviceInfo *info = XIQueryDevice(S.dpy, XIAllDevices, &n);
  memset(S.eraser_devices, 0, sizeof S.eraser_devices);
  for (int i = 0; i < n; i++) {
    char lower[256]; int k = 0;
    for (const char *c = info[i].name; *c && k < 255; c++) lower[k++] = (*c >= 'A' && *c <= 'Z') ? *c + 32 : *c;
    lower[k] = 0;
    if (strstr(lower, "eraser") && info[i].deviceid < 64) S.eraser_devices[info[i].deviceid] = 1;
  }
  XIFreeDeviceInfo(info);
}

static void write_diagnostics(void) {
  char path[600];
  config_path(path, sizeof path, "diagnostics.txt");
  FILE *f = fopen(path, "w");
  if (!f) return;
  fprintf(f, "screen %dx%d at %d,%d\nvisual depth %d (%s)\ncompositor %s\nshared memory %s\n", S.W, S.H, S.win_x, S.win_y, S.depth,
          S.argb ? "see-through" : "opaque", S.compositor ? "yes" : "no (showing a still picture of the screen)", S.use_shm ? "yes" : "no");
  if (S.backdrop_failed) fprintf(f, "couldn't read the screen: drawing on a blank page\n");
  fprintf(f, "font %s\nmenu size %d%%\n", S.font, (int)lround(UI * 100));
  if (S.frames) fprintf(f, "while drawing: %ld frames, %.2f ms average, %.2f ms slowest\n", S.frames, S.frame_ms_sum / S.frames, S.frame_ms_max);
  fclose(f);
}

static void select_input(Window w) {
  unsigned char bits[XIMaskLen(XI_LASTEVENT)] = { 0 };
  XIEventMask em = { XIAllMasterDevices, sizeof bits, bits };
  XISetMask(bits, XI_ButtonPress); XISetMask(bits, XI_ButtonRelease); XISetMask(bits, XI_Motion);
  XISetMask(bits, XI_TouchBegin); XISetMask(bits, XI_TouchUpdate); XISetMask(bits, XI_TouchEnd);
  if (w == M.win) XISetMask(bits, XI_Leave); // to stop lighting up a button
  if (XISelectEvents(S.dpy, w, &em, 1) != Success) note("touch input isn't available\n");
}

// The menu's buffers, for its size at the menu size UI.
static void make_menu_buffers(void) {
  M.m = S.argb ? SHADOW : 0;
  layout_menu(MARKER); // the tallest layout, with the colours
  M.ww = BAR_W + 2 * M.m;
  M.wh = M.full_h + 2 * M.m;
  layout_menu(S.tool);
  size_t n = (size_t)M.ww * M.wh;
  M.px = xalloc(n * 4); M.deco = xalloc(n * 4); M.xdeco = xalloc(n * 4);
  M.cov = (Cover){ xalloc(n), M.ww, M.wh }; M.glyph = (Cover){ xalloc(n), M.ww, M.wh }; M.xglyph = (Cover){ xalloc(n), M.ww, M.wh };
  M.img = XCreateImage(S.dpy, S.visual, S.depth, ZPixmap, 0, (char *)M.px, M.ww, M.wh, 32, 0);
  M.key[0] = -1; M.shown_h = -1;
  M.sel_x = col_x(row_col(R_MARKER + S.tool)); M.sel_y = M.row_y[R_MARKER + S.tool];
}

static void make_menu_window(void) {
  make_menu_buffers();
  XSetWindowAttributes wa = { 0 };
  wa.colormap = S.cmap; wa.border_pixel = 0; wa.background_pixel = 0;
  wa.override_redirect = True; // placed by us, above the board, never takes the keyboard
  wa.event_mask = ExposureMask | VisibilityChangeMask;
  M.win = XCreateWindow(S.dpy, S.root, 0, 0, M.ww, M.wh, 0, S.depth, InputOutput, S.visual,
                        CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect | CWEventMask, &wa);
  XStoreName(S.dpy, M.win, "Mathboard Overlay menu");
  XDefineCursor(S.dpy, M.win, XCreateFontCursor(S.dpy, XC_left_ptr));
  select_input(M.win);
  M.hovered = -1; M.rows_a = 1; M.fold = 0;
  render_icons();
}

// The menu size changed: the menu is drawn again at it, in the same place, and the settings panel with it.
static void set_ui_scale(double s) {
  if (fabs(s - UI) < 1e-9) return;
  UI = s;
  M.img->data = NULL; XDestroyImage(M.img); // its pixels are M.px, freed here
  free(M.px); free(M.deco); free(M.xdeco); free(M.cov.px); free(M.glyph.px); free(M.xglyph.px);
  free(M.bgs[0]); free(M.bgs[1]); M.bgs[0] = M.bgs[1] = NULL;
  stop_anim(&M.sel_x); stop_anim(&M.sel_y); // the highlight goes straight to its place at the new size
  make_menu_buffers();
  XResizeWindow(S.dpy, M.win, M.ww, M.wh);
  render_icons();
  int x = M.x, y = M.y;
  M.x = M.y = -100000;
  place_menu(x, y, NULL, NULL); // kept on screen at its new size
  if (P.win) {
    P.m = S.argb ? px(PANEL_SHADOW) : 0;
    panel_build(); panel_place(); panel_paint();
  }
  save_settings();
}

static void setup(void) {
  S.screen = DefaultScreen(S.dpy);
  S.root = RootWindow(S.dpy, S.screen);
  query_monitors();
  Mon *first = &mons[primary_monitor()];
  S.W = first->w; S.H = first->h; S.win_x = first->x; S.win_y = first->y;
  S.compositor = has_compositor() && !getenv("MATHBOARD_NO_COMPOSITOR");
  XVisualInfo vi;
  if (S.compositor && XMatchVisualInfo(S.dpy, S.screen, 32, TrueColor, &vi)) {
    S.visual = vi.visual; S.depth = 32; S.argb = 1;
  } else {
    S.visual = DefaultVisual(S.dpy, S.screen); S.depth = DefaultDepth(S.dpy, S.screen); S.argb = 0; S.compositor = 0;
  }
  S.cmap = XCreateColormap(S.dpy, S.root, S.visual, AllocNone);
  XSetWindowAttributes wa = { 0 };
  wa.colormap = S.cmap; wa.border_pixel = 0; wa.background_pixel = 0;
  wa.event_mask = ExposureMask | KeyPressMask | StructureNotifyMask | PropertyChangeMask;
  S.win = XCreateWindow(S.dpy, S.root, S.win_x, S.win_y, S.W, S.H, 0, S.depth, InputOutput, S.visual,
                        CWColormap | CWBorderPixel | CWBackPixel | CWEventMask, &wa);
  XStoreName(S.dpy, S.win, "Mathboard Overlay");
  XClassHint ch = { "mathboard-overlay", "Mathboard Overlay" };
  XSetClassHint(S.dpy, S.win, &ch);
  S.a_delete = XInternAtom(S.dpy, "WM_DELETE_WINDOW", False);
  S.a_opacity = XInternAtom(S.dpy, "_NET_WM_WINDOW_OPACITY", False);
  S.a_wm_state = XInternAtom(S.dpy, "WM_STATE", False);
  XSetWMProtocols(S.dpy, S.win, &S.a_delete, 1);
  struct { unsigned long flags, functions, decorations; long input; unsigned long status; } motif = { 2, 0, 0, 0, 0 };
  Atom mh = XInternAtom(S.dpy, "_MOTIF_WM_HINTS", False);
  XChangeProperty(S.dpy, S.win, mh, mh, 32, PropModeReplace, (unsigned char *)&motif, 5);
  S.gc = XCreateGC(S.dpy, S.win, 0, NULL);
  S.cur_draw = XCreateFontCursor(S.dpy, XC_crosshair);
  S.cur_erase = XCreateFontCursor(S.dpy, XC_dotbox);
  XDefineCursor(S.dpy, S.win, S.cur_draw);

  int ev, err, major = 2, minor = 2;
  if (!XQueryExtension(S.dpy, "XInputExtension", &S.xi_opcode, &ev, &err) || XIQueryVersion(S.dpy, &major, &minor) != Success) {
    note("XInput 2 is needed to read the pointer\n"); exit(1);
  }
  select_input(S.win);
  XSelectInput(S.dpy, S.root, PropertyChangeMask); // panels changing the work area
  const char *work[] = { "_NET_WORKAREA", "_GTK_WORKAREAS_D0", "_GTK_WORKAREAS_D1", "_GTK_WORKAREAS_D2", "_GTK_WORKAREAS_D3" };
  for (int i = 0; i < 5; i++) S.a_work[i] = XInternAtom(S.dpy, work[i], False);
  find_eraser_devices();
  make_image();
  make_buffers();
  if (!text_init(S.font, sizeof S.font)) note("no font found: the settings will have no words\n");
  make_menu_window();
}

static void resize_to(int w, int h) {
  if (w == S.W && h == S.H) return;
  if (S.use_shm) { XShmDetach(S.dpy, &S.shm); XSync(S.dpy, False); shmdt(S.shm.shmaddr); S.img->data = NULL; }
  XDestroyImage(S.img);
  free(S.ink); free(S.hl); free(S.bg); free(S.live.px); free(S.tip.px); free(S.fx.px);
  S.W = w; S.H = h; S.shm_busy = 0;
  S.dirty = (Rect){ 0, 0, 0, 0 }; // it was for the old size
  make_image(); make_buffers();
  grab_backdrop();
  S.fx_box = S.tip_box = S.live_box = (Rect){ 0, 0, 0, 0 };
  redraw_region(full_rect());
}

static void board_moved(void) {
  Window child;
  int x, y;
  if (XTranslateCoordinates(S.dpy, S.win, S.root, 0, 0, &x, &y, &child) && (x != S.win_x || y != S.win_y)) {
    int dx = x - S.win_x, dy = y - S.win_y;
    S.win_x = x; S.win_y = y;
    place_menu(M.x + dx, M.y + dy, NULL, NULL); // the menu keeps its place on the board
  }
}

// ---- Events ----

static void board_press(double x, double y, double t, int button, int touch, int dev, long id, int shift) {
  if (button != 1 && button != 3) return; // wheel, middle button: nothing here
  panel_close(); // a press outside closes the settings, and draws as well (as Mathboard's surface does)
  if (S.g.active && !S.g.finishing) { if (touch && S.g.touch) return; end_gesture(); } // a second touch (a palm) is ignored
  settle();
  if (!S.drawing) return;
  XSetInputFocus(S.dpy, S.win, RevertToParent, CurrentTime);
  start_gesture(x, y, t, S.tool == ERASER || button == 3 || (dev < 64 && S.eraser_devices[dev]), touch, id, shift);
}

static void handle_xi(XGenericEventCookie *c) {
  if (S.bench) return; // the bench draws its own strokes; a real mouse moving meanwhile mustn't join in
  if (c->evtype == XI_Leave) {
    Window w = ((XIEnterEvent *)c->data)->event;
    if (w == M.win) set_hover(-1);
    else if (w == P.win && P.win && P.hovered >= 0) { P.hovered = -1; P.dirty = 1; }
    return;
  }
  XIDeviceEvent *e = c->data;
  double t = (double)e->time;
  int on_menu = e->event == M.win, touch = c->evtype >= XI_TouchBegin && c->evtype <= XI_TouchEnd;
  int begin = c->evtype == XI_ButtonPress || c->evtype == XI_TouchBegin;
  int moving = c->evtype == XI_Motion || c->evtype == XI_TouchUpdate;
  int end = c->evtype == XI_ButtonRelease || c->evtype == XI_TouchEnd;
  if (!touch && (e->flags & XIPointerEmulated)) return; // a touch, already seen as one
  int button = touch ? 1 : e->detail;
  long id = touch ? e->detail : e->detail;

  if (P.win && (e->event == P.win || P.dragging >= 0)) { // the settings panel's (and a slider's drag, wherever it goes)
    if (touch && P.dragging < 0 && !begin) return;
    if (begin && button == 1) panel_press(e->event_x, e->event_y);
    else if (moving) panel_motion(e->event_x, e->event_y);
    else if (end) panel_release();
    return;
  }
  if (M.dragging) { // the drag is the menu's wherever the pointer goes
    if (touch != M.drag_touch || (touch && id != M.drag_id)) return;
    if (moving) menu_drag(e->root_x, e->root_y, t);
    else if (end && (touch || button == M.drag_id)) menu_release(t);
    return;
  }
  // the button under the mouse lights up; not while drawing or for touch, which has nothing hovering
  if (on_menu && moving && !touch) set_hover(S.g.active ? -1 : menu_row_at(e->event_x, e->event_y));
  if (begin && on_menu) {
    menu_press(e->event_x, e->event_y, e->root_x, e->root_y, t, touch, touch ? id : button, button);
    return;
  }
  if (on_menu && !S.g.active) return;
  int shift = (e->mods.effective & ShiftMask) != 0; // Shift draws a straight line
  if (begin) board_press(e->event_x, e->event_y, t, button, touch, e->sourceid, touch ? id : button, shift);
  else if (moving && S.g.active && S.g.touch == touch && (!touch || id == S.g.id)) {
    double x = e->event_x, y = e->event_y;
    if (on_menu) { x = e->root_x - S.win_x; y = e->root_y - S.win_y; } // over the menu: still the board's stroke
    move_gesture(x, y, t, shift);
  } else if (end && S.g.active && S.g.touch == touch && (touch ? id == S.g.id : button == S.g.id)) end_gesture();
}

static void handle_key(XKeyEvent *e) {
  if (!S.drawing) return; // keys are for the apps then
  KeySym k = XLookupKeysym(e, 0);
  int ctrl = e->state & ControlMask, shift = e->state & ShiftMask;
  if ((k == XK_Shift_L || k == XK_Shift_R) && S.g.active && !S.g.erase && !S.g.finishing) straighten();
  else if (k == XK_Escape) { if (panel_is_open()) panel_close(); else set_drawing(0); } // Esc closes the settings first
  else if (ctrl && k == XK_z && !shift) undo();
  else if (ctrl && ((k == XK_z && shift) || k == XK_y)) redo();
  else if (ctrl) return;
  else if (k == XK_d) pick_tool(MARKER);
  else if (k == XK_f) pick_tool(NIB);
  else if (k == XK_g) pick_tool(HIGHLIGHTER);
  else if (k == XK_e) pick_tool(ERASER);
  else if (k == XK_s) set_fill(!S.fill);
  else if (k == XK_F12) { S.show_fps = !S.show_fps; mark(S.fps_box); }
}

// The board was hidden by someone else (minimised): fold to the menu, as stopping drawing does.
static void board_gone(void) {
  S.mapped = 0;
  if (!S.drawing) return;
  settle();
  panel_close();
  S.drawing = 0;
  S.board_opacity = 1;
  animate(&M.rows_a, 0, 140, 0, EASE_IN, NULL);
  animate(&M.fold, 1, 220, 0, EASE_IN, hide_board);
}

static void handle_event(XEvent *ev) {
  if (ev->type == GenericEvent && ev->xcookie.extension == S.xi_opcode && XGetEventData(S.dpy, &ev->xcookie)) {
    handle_xi(&ev->xcookie);
    XFreeEventData(S.dpy, &ev->xcookie);
  } else if (S.use_shm && ev->type == S.shm_event) {
    frame_done();
  } else if (ev->type == Expose) {
    if (ev->xexpose.window == M.win) M.dirty = 1;
    else if (P.win && ev->xexpose.window == P.win) P.dirty = 1;
    else mark((Rect){ ev->xexpose.x, ev->xexpose.y, ev->xexpose.x + ev->xexpose.width, ev->xexpose.y + ev->xexpose.height });
  } else if (ev->type == VisibilityNotify && (ev->xvisibility.window == M.win || (P.win && ev->xvisibility.window == P.win))) {
    if (ev->xvisibility.state != VisibilityUnobscured) XRaiseWindow(S.dpy, ev->xvisibility.window); // keep the menu and panel on top
  } else if (ev->type == KeyPress) {
    handle_key(&ev->xkey);
  } else if (ev->type == MapNotify && ev->xmap.window == S.win) {
    S.mapped = 1; S.unmap_expected = 0;
    XRaiseWindow(S.dpy, M.win);
    board_moved();
    if (S.drawing) XSetInputFocus(S.dpy, S.win, RevertToParent, CurrentTime);
    mark(full_rect());
  } else if (ev->type == UnmapNotify && ev->xunmap.window == S.win) {
    if (S.unmap_expected) { S.mapped = 0; S.unmap_expected = 0; } else board_gone();
  } else if (ev->type == PropertyNotify && ev->xproperty.window == S.root) {
    // a panel came, went or changed size: the board fits the work area again, ink and all
    Atom a = ev->xproperty.atom;
    int work = 0;
    for (int i = 0; i < 5; i++) work |= a == S.a_work[i];
    if (work) {
      query_monitors();
      Mon *m = &mons[board_monitor()];
      if (m->x != S.win_x || m->y != S.win_y || m->w != S.W || m->h != S.H) move_board_to(board_monitor());
    }
  } else if (ev->type == PropertyNotify && ev->xproperty.atom == S.a_wm_state && ev->xproperty.window == S.win) {
    Atom type; int format; unsigned long n, after; unsigned char *data = NULL;
    if (XGetWindowProperty(S.dpy, S.win, S.a_wm_state, 0, 2, False, S.a_wm_state, &type, &format, &n, &after, &data) == Success && data) {
      if (n && ((long *)data)[0] == IconicState && S.drawing) board_gone();
      XFree(data);
    }
  } else if (ev->type == ConfigureNotify && ev->xconfigure.window == S.win) {
    resize_to(ev->xconfigure.width, ev->xconfigure.height);
    board_moved();
    XRaiseWindow(S.dpy, M.win);
  } else if (ev->type == ClientMessage) {
    if (ev->xclient.message_type == S.a_toggle) set_drawing(!S.drawing);
    else if ((Atom)ev->xclient.data.l[0] == S.a_delete) S.running = 0;
  } else if (ev->type == SelectionClear) {
    S.running = 0; // another copy took over
  }
}

static void tick(double now) {
  for (int i = 0; i < NANIM; i++) {
    Anim *a = &anims[i];
    if (!a->on || now < a->t0) continue;
    double p = a->dur > 0 ? (now - a->t0) / a->dur : 1;
    *a->v = a->from + (a->to - a->from) * ease(a->e, p);
    if (a->v == &S.board_opacity) set_board_opacity();
    else if (a->v == &P.shown) panel_place();
    else if (a->v >= M.hover && a->v < M.hover + NROWS) mark_menu_row((int)(a->v - M.hover));
    else M.dirty = 1;
    if (p >= 1) { a->on = 0; if (a->done) a->done(); }
  }
  if (M.gliding) glide_step(now);
}

// ---- The main loop ----

static void pump(void);

// One turn: handle what arrived, update, draw what changed, and wait for more.
static void loop_once(void) {
  pump();
  double t = now_ms();
  // Timed work (animations; the stroke's reeling, catching up and hold ring) runs at most every FRAME_MS, so
  // holding still doesn't redraw as fast as the X server can take it. What the pointer did is drawn at once.
  int due = t >= S.next_frame;
  if (due) { S.next_frame = t + FRAME_MS; tick(t); }
  if (S.g.active && !S.shm_busy && (due || S.g.changed || S.g.snap_changed)) update_live();
  if (S.show_fps && t - S.fps_t0 >= 500) {
    snprintf(S.fps_text, sizeof S.fps_text, "%.0f fps %.1fms", S.fps_frames * 1000.0 / (t - S.fps_t0), S.frames ? S.frame_ms_sum / S.frames : 0.0);
    S.fps_t0 = t; S.fps_frames = 0; mark(S.fps_box);
  }
  apply_reshape();
  paint_menu();
  if (P.open && P.dirty) panel_paint();
  if (!S.shm_busy) present();
  XFlush(S.dpy);
  int busy = animating() || M.gliding || S.g.active;
  int timeout = S.shm_busy ? 50 : busy ? (int)fmax(1, ceil(S.next_frame - now_ms())) : S.show_fps ? 250 : -1;
  struct pollfd p = { ConnectionNumber(S.dpy), POLLIN, 0 };
  if (!XPending(S.dpy)) poll(&p, 1, timeout);
}

// ---- Bench: draw strokes through the same path as the pointer, timing each frame ----

static void pump(void) {
  while (XPending(S.dpy)) { XEvent ev; XNextEvent(S.dpy, &ev); handle_event(&ev); }
}
static void wait_frame(void) {
  tick(now_ms());
  apply_reshape();
  paint_menu();
  if (P.open && P.dirty) panel_paint();
  present();
  while (S.shm_busy) { XEvent ev; XNextEvent(S.dpy, &ev); handle_event(&ev); }
}
static void run_for(double ms) {
  for (double until = now_ms() + ms; now_ms() < until;) { pump(); wait_frame(); struct timespec ts = { 0, 4000000 }; nanosleep(&ts, NULL); }
}

static void dump_ppm(const char *path, const uint32_t *px, int w, int h, int stride) {
  FILE *f = fopen(path, "wb");
  if (!f) return;
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (size_t i = 0; i < (size_t)w * h; i++) {
    uint32_t c = over(px[i / w * stride + i % w], 0xffe8eaedu);
    fputc(c >> 16 & 255, f); fputc(c >> 8 & 255, f); fputc(c & 255, f);
  }
  fclose(f);
}

// Draws a sketch, holds still at its end until it snaps, and lets go, timing the frames while holding.
static void bench_shape(const char *what, const double *xy, int n, int shift, double *t) {
  board_press(xy[0], xy[1], *t, 1, 0, 2, 1, shift);
  for (int i = 1; i < n; i++) { *t += 8; move_gesture(xy[2 * i], xy[2 * i + 1], *t, shift); update_live(); wait_frame(); }
  double worst = 0;
  int ring_dumped = 0;
  long frames0 = S.fps_frames;
  for (double until = now_ms() + 700; now_ms() < until;) {
    double c0 = now_ms();
    loop_once(); // as the program runs, timers and all
    worst = fmax(worst, now_ms() - c0);
    const char *dump = getenv("MATHBOARD_DUMP");
    if (dump && !strcmp(what, "circle") && !ring_dumped && event_now() - S.g.still_t > 0.75 * SNAP_HOLD_MS) { // the hold ring, filling
      char path[600];
      snprintf(path, sizeof path, "%s-hold-ring.ppm", dump);
      int x0 = (int)S.g.cx - 30, y0 = (int)S.g.cy - 30;
      if (x0 >= 0 && y0 >= 0 && x0 + 60 <= S.W && y0 + 60 <= S.H) dump_ppm(path, S.fb + (size_t)y0 * S.W + x0, 60, 60, S.W);
      ring_dumped = 1;
    }
  }
  long held_frames = S.fps_frames - frames0;
  int name = S.g.snapped ? S.g.snap.name : SHAPE_NONE;
  end_gesture();
  while (S.g.active) { update_live(); wait_frame(); }
  printf("%-12s %-9s %s, recognised in %.2f ms; holding still 700 ms drew %ld frames\n", what, shape_name(name),
         shift ? "with Shift" : "after holding still", S.snap_ms, held_frames);
  (void)worst;
}

static void bench_shapes(void) {
  pick_tool(MARKER);
  set_fill(1); // closed shapes filled (not saved: it's the bench)
  run_for(100);
  double t = 800000, xy[2 * 400];
  int n = 0;
  for (int i = 0; i <= 110; i++) { // a circle, overshooting
    double a = i / 100.0 * 2 * M_PI, r = 150 + 4 * sin(i / 5.0);
    xy[2 * n] = 700 + r * cos(a); xy[2 * n + 1] = 400 + r * sin(a); n++;
  }
  bench_shape("circle", xy, n, 0, &t);
  const double rect[] = { 300, 200, 650, 205, 645, 500, 302, 497, 298, 215 }, arrow[] = { 300, 650, 800, 640, 745, 612, 800, 640, 748, 672 };
  const double *paths[] = { rect, arrow };
  const char *names[] = { "rectangle", "arrow" };
  for (int k = 0; k < 2; k++) {
    n = 0;
    for (int c = 1; c < 5; c++) {
      const double *a = paths[k] + 2 * (c - 1), *b = paths[k] + 2 * c;
      int steps = (int)ceil(hypot(b[0] - a[0], b[1] - a[1]) / 6);
      for (int i = c == 1 ? 0 : 1; i <= steps; i++) { xy[2 * n] = a[0] + (b[0] - a[0]) * i / steps; xy[2 * n + 1] = a[1] + (b[1] - a[1]) * i / steps + (i % 3) * 0.7; n++; }
    }
    bench_shape(names[k], xy, n, 0, &t);
  }
  n = 0;
  for (int i = 0; i <= 60; i++) { xy[2 * n] = 900 + i * 6; xy[2 * n + 1] = 100 + i * 8 + 20 * sin(i / 6.0); n++; }
  bench_shape("wavy line", xy, n, 1, &t);
  const char *dump = getenv("MATHBOARD_DUMP");
  if (dump) {
    char path[600];
    snprintf(path, sizeof path, "%s-shapes.ppm", dump);
    int w = S.W < 1300 ? S.W : 1300, h = S.H < 720 ? S.H : 720;
    dump_ppm(path, S.fb, w, h, S.W);
  }
}

static void bench(void) {
  run_for(600); // let the window manager place us
  const char *names[] = { "marker", "nib", "highlighter", "eraser" };
  for (int tool = 0; tool < 4; tool++) {
    pick_tool(tool);
    run_for(250);
    S.frames = 0; S.frame_ms_sum = S.frame_ms_max = 0;
    double t = 100000.0 * (tool + 1), worst = 0, sum = 0;
    long n = 0;
    for (int s = 0; s < 3; s++) {
      double x = 300, y = 200 + s * 250;
      board_press(x, y, t, 1, 0, 2, 1, 0);
      for (int i = 0; i < 150; i++) {
        x = 300 + i * 9; y = 200 + s * 250 + sin(i / 8.0) * 80; t += 8;
        move_gesture(x, y, t, 0);
        double c0 = now_ms();
        update_live();
        wait_frame();
        double c = now_ms() - c0; sum += c; n++; if (c > worst) worst = c;
      }
      end_gesture();
      while (S.g.active) { update_live(); wait_frame(); }
    }
    printf("%-12s %ld frames: %.3f ms average, %.3f ms slowest (update + draw + X server done)\n", names[tool], n, sum / n, worst);
  }
  bench_shapes();
  const char *dump = getenv("MATHBOARD_DUMP");
  if (dump) { // the menu while folding, at a few points, as images: <dump>-menu-<k>.ppm
    char path[600];
    for (int k = 0; k <= 4; k++) {
      M.fold = k / 4.0; M.rows_a = 1 - fmin(1, k / 3.0); M.extras_a = k == 4; M.dirty = 1; paint_menu();
      snprintf(path, sizeof path, "%s-menu-%d.ppm", dump, k);
      dump_ppm(path, M.px, M.ww, M.wh, M.ww);
    }
    M.fold = 0; M.rows_a = 1; M.extras_a = 0; M.dirty = 1;
    // hovering, through the same partial repaints as the pointer: a colour lit, then halfway from Clear to Undo
    pick_tool(MARKER); run_for(300);
    set_hover(R_C2); run_for(250);
    snprintf(path, sizeof path, "%s-menu-hover-1.ppm", dump); dump_ppm(path, M.px, M.ww, M.wh, M.ww);
    set_hover(R_CLEAR); run_for(250); set_hover(R_UNDO); run_for(60);
    snprintf(path, sizeof path, "%s-menu-hover-2.ppm", dump); dump_ppm(path, M.px, M.ww, M.wh, M.ww);
    set_hover(-1); run_for(250);
    // the settings panel for each tool, then the menu and panel at 150%
    const char *tools[] = { "marker", "nib", "highlighter", "eraser" };
    for (int t = 0; t < 4; t++) {
      pick_tool(t);
      panel_toggle(t, R_MARKER + t);
      run_for(300);
      snprintf(path, sizeof path, "%s-panel-%s.ppm", dump, tools[t]);
      dump_ppm(path, P.px, P.ww, P.wh, P.ww);
      panel_close(); run_for(200);
    }
    pick_tool(MARKER);
    set_ui_scale(1.5);
    panel_toggle(MARKER, R_SETTINGS);
    run_for(300);
    snprintf(path, sizeof path, "%s-menu-150.ppm", dump); dump_ppm(path, M.px, M.ww, M.wh, M.ww);
    snprintf(path, sizeof path, "%s-panel-150.ppm", dump); dump_ppm(path, P.px, P.ww, P.wh, P.ww);
    panel_close(); set_ui_scale(1); run_for(200);
  }
  // fold and unfold, then report
  set_drawing(0); run_for(500);
  printf("after stopping drawing: board %s, menu %d px tall\n", S.mapped ? "still shown" : "hidden", M.shown_h);
  set_drawing(1); run_for(500);
  printf("after starting again: board %s, menu %d px tall\n", S.mapped ? "shown" : "hidden", M.shown_h);
  // drag the menu by its grip to the middle of each monitor in turn: the board should follow it
  for (int i = 0; i < nmons; i++) {
    double t = 900000.0 + i * 1000, gx = M.x + BAR_W / 2.0, gy = M.y + INSET + GRIP_H / 2.0;
    menu_press(M.m + BAR_W / 2.0, M.m + INSET + GRIP_H / 2.0, gx, gy, t, 0, 1, 1);
    double tx = mons[i].x + mons[i].w / 2.0, ty = mons[i].y + 100;
    for (int k = 1; k <= 20; k++) { t += 16; menu_drag(gx + (tx - gx) * k / 20, gy + (ty - gy) * k / 20, t); }
    menu_release(t + 200); // held still before letting go: put down, not thrown
    run_for(500);
    printf("menu put on monitor %d (%dx%d at %d,%d): menu at %d,%d, board %dx%d at %d,%d, %s\n", i, mons[i].w, mons[i].h,
           mons[i].x, mons[i].y, M.x, M.y, S.W, S.H, S.win_x, S.win_y, S.mapped ? "shown" : "hidden");
  }
  printf("screen %dx%d, %s, compositor %s, shared memory %s\n", S.W, S.H, S.argb ? "see-through" : "opaque",
         S.compositor ? "yes" : "no", S.use_shm ? "yes" : "no");
}

// ---- Main ----

static volatile sig_atomic_t stop_requested;
static void on_signal(int sig) { (void)sig; stop_requested = 1; }

int main(int argc, char **argv) {
  int toggle = 0;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--toggle")) toggle = 1;
    else if (!strcmp(argv[i], "--bench")) S.bench = 1;
    else { note("usage: %s [--toggle | --bench]\n", argv[0]); return 2; }
  }
  S.dpy = XOpenDisplay(NULL);
  if (!S.dpy) { note("can't open the display (is this an X11 session?)\n"); return 1; }
  XSetErrorHandler(on_error);
  S.a_toggle = XInternAtom(S.dpy, "_MATHBOARD_OVERLAY_TOGGLE", False);
  S.a_owner = XInternAtom(S.dpy, "_MATHBOARD_OVERLAY", False);
  Window owner = XGetSelectionOwner(S.dpy, S.a_owner);
  if (owner != None && !S.bench) {
    if (toggle) {
      XEvent ev = { 0 };
      ev.xclient.type = ClientMessage; ev.xclient.window = owner; ev.xclient.message_type = S.a_toggle; ev.xclient.format = 32;
      XSendEvent(S.dpy, owner, False, NoEventMask, &ev);
      XFlush(S.dpy);
    }
    return 0;
  }
  S.tool = MARKER;
  S.show_string = 1; S.eraser_r = ERASER_RADIUS;
  memcpy(pen_defaults, pens, sizeof pens);
  if (!S.bench) load_settings(); // the bench always starts the same
  setup();
  if (S.tool == ERASER) XDefineCursor(S.dpy, S.win, S.cur_erase);
  if (!S.bench) XSetSelectionOwner(S.dpy, S.a_owner, S.win, CurrentTime);
  S.running = 1;
  load_menu();
  int mon = monitor_at(M.x + BAR_W / 2, M.y + INSET + GRIP_H / 2); // start where the menu was left
  if (mon != board_monitor()) move_board_to(mon);
  XMapRaised(S.dpy, M.win);
  S.drawing = 1;
  show_board();
  S.board_opacity = 1; set_board_opacity();
  M.dirty = 1;
  write_diagnostics();
  if (S.bench) { bench(); return 0; }

  struct sigaction sa = { 0 };
  sa.sa_handler = on_signal; // no SA_RESTART: poll returns, and the loop ends tidily
  sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL); sigaction(SIGHUP, &sa, NULL);
  S.fps_t0 = now_ms();
  while (S.running && !stop_requested) loop_once();
  write_diagnostics();
  XCloseDisplay(S.dpy);
  return 0;
}
