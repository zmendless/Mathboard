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
#include "pngfile.h"
#include "portal.h"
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
#include <fcntl.h>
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
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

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
#define SNAP_HOLD_MS 900     // this still (longer than Mathboard's 550 ms: a pause while writing kept turning into a shape)
#define SNAP_STILL_PX 6      // moving less than this is still
#define SNAP_MAX_LENGTH 5000 // longer strokes are writing, not shapes
#define SNAP_CANCEL_PX 10    // moving this far from where it snapped undoes it (a line or arrow follows instead)
#define HOLD_RING_DELAY 0.45 // the ring that fills while holding shows after this much of the hold (about 400 ms)

enum { MARKER, NIB, HIGHLIGHTER, ERASER };
typedef struct { InkLook look; int hl; uint32_t color; const uint32_t *colors; int straight; } Pen; // straight: lines only
static const uint32_t INK_COLORS[] = { 0x1f2328, 0x1d5fd1, 0xd1361d, 0x178a3c };
static const uint32_t HL_COLORS[] = { 0xffd400, 0x7ee07e, 0xff8fc7, 0x7cc7ff };
static Pen pens[3] = {
  [MARKER] = { { 12, 30, 8, 180, 0, 40, 40, 0, 0, 0 }, 0, 0x1d5fd1, INK_COLORS },
  [NIB] = { { 12, 14, 4, 80, 0, 3, 6, 1, 40, 0 }, 0, 0x1f2328, INK_COLORS },
  [HIGHLIGHTER] = { { 22, 10, 6, 180, 0, 0, 0, 1, 75, 0.16 }, 1, 0xffd400, HL_COLORS, 0 },
};
// The first tool has two independent looks, sharing only the selected ink colour.
// Fountain stabilisation is a percentage, not the marker's string length in pixels.
static const InkLook fountain_default = { 13, 4, 1.35, 96, 0, 0, 0, 0, 0, 1 }; // nibEdge > 0 marks it a fountain pen (ink.c: fountain_radii)
static InkLook alternate;
static int fountain;
static void swap_pen_style(void) {
  InkLook previous = pens[MARKER].look;
  pens[MARKER].look = alternate;
  alternate = previous;
  fountain = !fountain;
}

static Pen pen_defaults[3]; // as above, for "Reset this pen"
// The pen panel's settings (app.js: THICKNESS_PRESETS, SLIDERS, SHARP_ENDS)
static const double THICKNESS[4][3] = { { 5, 12, 20 }, { 6, 12, 18 }, { 12, 22, 32 }, { 6, 13, 18 } };
static double preset(int tool, int index) { return THICKNESS[tool == MARKER && fountain ? 3 : tool][index]; }
#define SHARP_ENDS 40 // the taper "Sharp ends" turns on, for pens with none by default

// ---- State ----

typedef struct { InkPts pts; InkLook look; uint32_t color; int hl, alive, pen, fill; Rect box; Shape *shape; } Stroke; // shape: a snapped shape, not ink
typedef struct { int *ids, n, alive; } Op; // these strokes became alive (drawn, redone) or not (erased, cleared)
typedef struct { double x, y; } P2;

static struct {
  Display *dpy; int screen; Window root, win; Visual *visual; Colormap cmap; int depth, argb, compositor;
  int W, H, win_x, win_y;            // the board's size and where it is on the screen
  int xwayland;                      // an X server inside a Wayland desktop: the screen can't be read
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

  // Snip: a still picture of the screen, a part of it chosen by dragging, saved and put on the clipboard
  struct {
    int on;               // 1: choosing the part, 2: taken (the flash fading), 3: reading the screen,
                          // 4: waiting for the desktop's picture (Wayland), 5: for its own screenshot tool's
    double asked_t, again_t; // when the desktop was asked (4, 5); when to ask it again, if it showed its question
    int was_drawing, dragging, touch, asked_again, fronted; long id;
    double ax, ay, bx, by; // the drag, on the board
    Rect sel, hint_box, cancel_box; // the part chosen; where the hint is, and its Cancel button
    uint32_t *shot;       // the screen as it was, the board's size
    uint32_t *taken; int taken_w, taken_h; // the part taken, shown enlarged once the snip ends
    uint32_t *taken_back; int taken_x, taken_y; // and the screen it was taken from (the board's size), where it was
    uint32_t *hint; int hint_w, hint_h; // the hint, drawn once
    double flash;         // animated: 1 .. 0 once taken
  } snip;
  struct { uint8_t *data; size_t n; Time time; } clip; // what we put on the clipboard (a PNG), and when
  Time event_time;        // the X server's time of the last input (taking the clipboard needs one)
  double close_armed;     // Close was pressed once: until when a second press closes (0: not armed)
  long changes, saved_changes; double change_t; // the drawing changed (counted), as saved, and when last
  Atom a_clipboard, a_targets, a_png, a_timestamp, a_save_targets, a_clip_manager;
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

// Words are in Turkish when the system's language is (Pardus, in Turkish schools), else in English.
static int TR;
static const char *L(const char *en, const char *tr) { return TR ? tr : en; }
static void pick_language(void) {
  const char *vars[] = { "LC_ALL", "LC_MESSAGES", "LANG" };
  for (int i = 0; i < 3; i++) {
    const char *v = getenv(vars[i]);
    if (v && *v) { TR = !strncmp(v, "tr", 2); return; }
  }
}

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
#define NANIM 48
static int reduced_motion;
static Anim anims[NANIM];

// Animate *v to `to` after `delay` ms over `dur` ms, replacing any animation of *v; done() runs at the end.
static void animate(double *v, double to, double dur, double delay, Ease e, void (*done)(void)) {
  if (reduced_motion) { dur = 0; delay = 0; } // finish on tick so window updates still run
  Anim *slot = NULL;
  for (int i = 0; i < NANIM; i++) if (anims[i].on && anims[i].v == v) slot = &anims[i];
  for (int i = 0; i < NANIM && !slot; i++) if (!anims[i].on) slot = &anims[i];
  if (!slot) { // no room: jump to the end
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

// A snip, shown enlarged on the board after it's taken, to draw on: its pixels (src), and the board's background
// made from it (view: the picture fitted to the board, on dark grey). The scissors, lit meanwhile, go back.
static struct {
  uint32_t *src; int w, h;
  uint32_t *view;
  uint32_t *back; int bw, bh, sx, sy; // the screen it was taken from (the part at sx, sy in it), round it (or NULL)
  int *aside, naside;         // the drawing that was there before, set aside while it's shown
} Z;

static void composite_snip(Rect r);
static void composite(Rect r) {
  if (S.snip.shot) { composite_snip(r); return; }
  int live = S.g.active && !S.g.erase;
  int livehl = live && S.g.pen->hl, snapped = live && S.g.snapped; // snapped: only the shape (in tip) shows
  uint32_t livec = live ? S.g.pen->color : 0;
  for (int y = r.y0; y < r.y1; y++) {
    size_t row = (size_t)y * S.W;
    uint32_t *out = S.fb + row, *ink = S.ink + row, *hl = S.hl + row, *bg = Z.view ? Z.view + row : S.bg ? S.bg + row : NULL;
    uint8_t *lv = S.live.px + row, *tp = S.tip.px + row, *fx = S.fx.px + row;
    for (int x = r.x0; x < r.x1; x++) {
      uint32_t o = S.paper && !Z.view ? paper_at(x, y) : bg ? bg[x] : 0, h = hl[x], k = ink[x];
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
  S.changes++; S.change_t = now_ms();
  for (int i = S.nops - S.undone; i < S.nops; i++) free(S.ops[i].ids); // a new change drops what could be redone
  S.nops -= S.undone; S.undone = 0;
  if (S.nops == S.cap_ops) { S.cap_ops = S.cap_ops ? S.cap_ops * 2 : 64; S.ops = realloc(S.ops, sizeof(Op) * S.cap_ops); }
  S.ops[S.nops++] = (Op){ ids, n, alive };
}

static void apply_op(Op *op, int forward) {
  S.changes++; S.change_t = now_ms();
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

// A short time-based filter suppresses tiny movements. Limit the spatial lag
// even on a fast flick, and reduce it further when reversing direction.
static void fountain_move(double t, double dt) {
  double amount = S.g.pen->look.stabilizer / 100;
  double dx = S.g.cx - S.g.bx, dy = S.g.cy - S.g.by;
  double lag = 1 + 18 * amount;
  double tau = 90 * amount;
  if (S.g.nhist >= 3) {
    P2 a = S.g.hist[S.g.nhist - 3], b = S.g.hist[S.g.nhist - 2];
    if ((b.x - a.x) * (S.g.cx - b.x) + (b.y - a.y) * (S.g.cy - b.y) < 0)
      lag *= 0.35;
  }
  double residual = tau > 0 ? exp(-fmax(1, dt) / tau) : 0;
  double d = hypot(dx, dy);
  if (d > lag) residual = fmin(residual, lag / d);
  S.g.bx = S.g.cx - residual * dx;
  S.g.by = S.g.cy - residual * dy;
  emit(t);
}

// The brush heads for the place the pointer was a string's length ago along its own path, not straight for the
// pointer: so it goes round a sharp turn (the top of an m, a cusp) instead of cutting across it. It moves only
// once that place is PATH_SLACK away (or the string's length, if shorter), which keeps small tremors out of the line.
#define PATH_SLACK 3
static void pull(double t) {
  double len = string_length(), tx = S.g.cx, ty = S.g.cy, rem = len;
  const P2 *H = S.g.hist;
  for (int i = S.g.nhist - 1; i > 0 && rem > 0; i--) {
    double seg = hypot(H[i].x - H[i - 1].x, H[i].y - H[i - 1].y);
    if (seg >= rem) { double f = rem / seg; tx = H[i].x + (H[i - 1].x - H[i].x) * f; ty = H[i].y + (H[i - 1].y - H[i].y) * f; break; }
    rem -= seg; tx = H[i - 1].x; ty = H[i - 1].y;
  }
  double dx = tx - S.g.bx, dy = ty - S.g.by, d = hypot(dx, dy), slack = fmin(PATH_SLACK, len); // no string: no lag
  if (d <= slack) return;
  double k = (d - slack) / d;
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

// MATHBOARD_RECORD=file: each stroke's pointer events (B/M: time x y) and the points it gave the ink (P: x y speed),
// for replaying real handwriting offline while working on how ink looks.
static FILE *recording(void) {
  static FILE *f;
  static int tried;
  if (!tried) { tried = 1; const char *p = getenv("MATHBOARD_RECORD"); if (p) f = fopen(p, "a"); }
  return f;
}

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
  if (recording()) { const InkLook *l = &S.g.pen->look; fprintf(recording(), "S %d %g %g %g %g %g %g %g %d %g %g\nB %.3f %.3f %.3f\n", S.tool, l->size, l->stabilizer, l->smoothing, l->cornerAngle, l->thinning, l->taperStart, l->taperEnd, l->nib, l->nibAngle, l->nibEdge, t, x, y); }
  S.g.hist[S.g.nhist++] = (P2){ x, y };
  S.g.start_x = S.g.still_x = x; S.g.start_y = S.g.still_y = y; S.g.still_t = t;
  S.tip_box = S.live_box = (Rect){ 0, 0, 0, 0 };
  emit(t);
  if (shift || S.g.pen->straight) straighten();
}

static void move_gesture(double x, double y, double t, int shift) {
  double dt = t - S.g.last_move_t;
  if (S.g.erase) { erase_at(x, y); return; }
  if (S.g.finishing) return;
  if (recording()) fprintf(recording(), "M %.3f %.3f %.3f\n", t, x, y);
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
  if (ink_fountain(&S.g.pen->look)) fountain_move(t, dt);
  else pull(t);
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
  int string = !ink_fountain(look) && S.show_string && look->stabilizer > 0 && !S.g.finishing && !S.g.snapped;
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
      ink_raster_live(p, n, look, S.g.upto, settled, INK_OUTLINE_TOLERANCE, &S.live, full_rect());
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
      ink_raster_live(p, n, look, S.g.upto, n, INK_OUTLINE_TOLERANCE, &S.tip, full_rect());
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
  if (recording()) {
    for (int i = 0; i < S.g.raw.n; i++) fprintf(recording(), "P %g %g %g\n", S.g.raw.p[i].x, S.g.raw.p[i].y, S.g.raw.p[i].v);
    fputs("E\n", recording());
    fflush(recording());
  }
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
  else if (ink_fountain(&S.g.pen->look)) {
    S.g.bx = S.g.cx; S.g.by = S.g.cy;
    emit(S.g.last_move_t);
    finish_stroke();
  }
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
// pens and its last line (Snip and close): the rows between fold away and the last line rides up with the bottom.
enum { R_GRIP, R_MARKER, R_NIB, R_HL, R_ERASER, R_SEP1, R_C0, R_C1, R_C2, R_C3, R_SEP2, R_UNDO, R_REDO, R_SEP3,
       R_PAPER, R_CLEAR, R_SETTINGS, R_HIDE, R_SNIP, R_CLOSE, NROWS };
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
#define RADIUS px(15)      // the bar's corners
#define CELL_RADIUS (10 * UI) // a button's
#define SHADOW px(36)    // room round the bar for its shadow, when the window can be see-through
#define SAVED_MENU "menu-position"
// --bar, --bar-on, --bar-tool and --bar-fg; the others are black at some alpha: --bar-icon, --bar-faint,
// --bar-hover, --bar-dim, --bar-ring and --bar-sep.
#define BAR 0xf8fafbu
#define BAR_ON 0xdcefedu
#define BAR_TOOL 0x9ce5d6u
#define BAR_FG 0x132f38u
#define ACCENT 0x08796eu
enum { ICON_A = 184, FAINT_A = 64, HOVER_A = 15, DIM_A = 100, RING_A = 48, SEP_A = 24 };
// Hovering fades a button's tint in and out (.icon-btn and .tool: 0.12s ease; .swatch: 0.15s ease-out).
static const Ease EASE_CSS = { 0.25, 0.1, 0.25, 1 }, EASE_OUT_CSS = { 0, 0, 0.58, 1 };

static struct {
  Window win; XImage *img; uint32_t *px; int ww, wh, m; // window size; m: the shadow margin
  int x, y;              // the bar's top left corner on the screen
  int row_y[NROWS], row_h[NROWS], full_h, short_h;
  uint32_t *bg, *bgs[2]; // the bar and its shadow at full height (bgs: with and without the colours, drawn once)
  uint32_t *deco;        // pre-drawn marks in their own colours (dots, lines, colours)
  Cover cov, glyph;      // a scratch mask; the icons, coloured as they're shown
  double fold, rows_a, sel_x, sel_y; // animated: 0 full .. 1 folded; fading rows; the selected pen's highlight
  double tap; int tapped;
  double hover[NROWS];   // animated: how lit up each button is by the pointer
  int hovered;           // the button under the pointer, or -1
  int dirty, band_y0, band_y1, key[11], shown_h; // dirty: repaint it all; band: repaint just these rows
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
enum { SL_SIZE, SL_STAB, SL_NIB, SL_ERASER, SL_FOUNTAIN };
enum { CK_SHARP, CK_STRING, CK_STRAIGHT, CK_ERASE_HL, CK_FILL, CK_FOUNTAIN, CK_COUNT };
static double switch_offset[CK_COUNT];
static const int MENU_SIZES[] = { 100, 125, 150, 200 };
// Words in English and Turkish (TR: the system's language is Turkish), as { English, Turkish }.
static const char *TOOL_TITLES[][2] = { { "Marker", "Kalem" }, { "Calligraphy nib", "Hat kalemi" }, { "Highlighter", "Fosforlu kalem" }, { "Eraser", "Silgi" } };
static const struct { const char *label[2], *unit; double min, max, step; } SLIDER[] = {
  [SL_FOUNTAIN] = { { "Stroke stabilisation", "Çizgi düzeltme" }, "%", 0, 100, 1 },
  [SL_SIZE] = { { "Thickness", "Kalınlık" }, " px", 1, 40, 0.5 }, [SL_STAB] = { { "Stabiliser", "Titreme düzeltme" }, " px", 0, 60, 1 },
  [SL_NIB] = { { "Nib angle", "Uç açısı" }, "°", 0, 175, 5 }, [SL_ERASER] = { { "Size", "Boyut" }, " px", 3, 40, 1 }, // the eraser's radius, shown across
};
static const char *CHECK_LABEL[][2] = { { "Sharp ends", "Sivri uçlar" }, { "Show stabiliser string", "Düzeltme ipini göster" },
  { "Straight lines", "Düz çizgiler" }, { "Erase highlighter only", "Yalnızca fosforluyu sil" }, { "Fill closed shapes", "Kapalı şekilleri doldur" }, { "Fountain pen", "Dolma kalem" } };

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
static int row_at_bottom(int r) { return r == R_SNIP || r == R_CLOSE; } // the last line, which stays with the bottom
static int row_in_short(int r) { return r <= R_ERASER || row_at_bottom(r); }
static int row_selected(int r) { return is_pen(r) && r - R_MARKER == S.tool; }
static int row_disabled(int r) { return (r == R_UNDO && S.nops - S.undone <= 0) || (r == R_REDO && S.undone <= 0); }
static int row_on(int r) { // the paper button while it's on, the settings button while they're open, the current colour
  return (r == R_PAPER && S.paper) || (r == R_SNIP && Z.view) || (r == R_SETTINGS && panel_is_open()) || (is_swatch(r) && S.tool < ERASER && pens[S.tool].colors[r - R_C0] == pens[S.tool].color);
}
static int row_hoverable(int r) { return r >= 0 && r != R_GRIP && !is_sep(r) && !row_disabled(r); }

// The menu's lines, top to bottom: one row across ({ row, -1 }), a pair, or one in the right column ({ -1, row }).
static const int LINES[][2] = { { R_GRIP, -1 }, { R_MARKER, R_NIB }, { R_HL, R_ERASER }, { R_SEP1, -1 }, { R_C0, R_C1 }, { R_C2, R_C3 },
                                { R_SEP2, -1 }, { R_UNDO, R_REDO }, { R_SEP3, -1 }, { R_PAPER, R_CLEAR }, { R_SETTINGS, R_HIDE }, { R_SNIP, R_CLOSE } };
#define NLINES (int)(sizeof LINES / sizeof LINES[0])
// Which column a row is in, or -1 across the bar.
static int row_col(int r) {
  for (int l = 0; l < NLINES; l++) {
    if (LINES[l][1] == r) return 1;
    if (LINES[l][0] == r) return LINES[l][1] >= 0 ? 0 : -1;
  }
  return -1;
}

// Lays the lines out with Mathboard's gaps (3px, 2px between colours). The colours and the line after them are
// for pens only.
static void layout_menu(int tool) {
  int y = INSET, prev = -1;
  for (int l = 0; l < NLINES; l++) {
    int a = -1, shown = 0;
    for (int k = 0; k < 2; k++) { // a line shows if either of its rows does
      int r = LINES[l][k];
      if (r >= 0 && (tool != ERASER || !(is_swatch(r) || r == R_SEP2))) { shown = 1; if (a < 0) a = r; }
    }
    if (shown && prev >= 0) y += is_swatch(a) && is_swatch(prev) ? SWATCH_GAP : GAP;
    for (int k = 0; k < 2; k++) {
      int r = LINES[l][k];
      if (r < 0) continue;
      M.row_h[r] = shown && (tool != ERASER || !(is_swatch(r) || r == R_SEP2)) ? row_height(r) : 0;
      M.row_y[r] = y;
    }
    if (shown) { y += row_height(a); prev = a; }
  }
  M.full_h = y + INSET;
  M.short_h = M.row_y[R_ERASER] + TOOL_H + GAP + BTN + INSET; // the pens, then the last line
}

// A box w wide, centred in column c (or across the bar, c = -1).
static Rect placed(int c, int w, int y0, int h) {
  int x = c < 0 ? (BAR_W - w) / 2 : col_x(c) + (COL_W - w) / 2;
  return (Rect){ M.m + x, y0, M.m + x + w, y0 + h };
}
static double bar_height(void) { return M.full_h + (M.short_h - M.full_h) * M.fold; }
// How far up the last line is, the bar being h tall (it stays with the bottom as the menu folds).
static int bottom_dy(int h) { return h - M.full_h; }
// A row's own box in the window as laid out (in the full menu), and as shown with the bar h tall.
static Rect row_rect(int r) { return placed(row_col(r), row_width(r), M.m + M.row_y[r], M.row_h[r]); }
static Rect row_shown(int r, int h) {
  Rect c = row_rect(r);
  if (row_at_bottom(r)) { c.y0 += bottom_dy(h); c.y1 += bottom_dy(h); }
  return c;
}

// Blend what's in the scratch mask, inside `r`, onto `dst` (window-sized) in a colour, and clear the mask there.
static void fill_cov(uint32_t *dst, Rect r, uint32_t color, unsigned alpha) {
  r = rect_meet(r, (Rect){ 0, 0, M.ww, M.wh });
  for (int y = r.y0; y < r.y1; y++) for (int x = r.x0; x < r.x1; x++) {
    size_t i = (size_t)y * M.ww + x;
    if (M.cov.px[i]) { dst[i] = over(premul(color, M.cov.px[i] * alpha / 255), dst[i]); M.cov.px[i] = 0; }
  }
}

// Blend what's in mask `m` inside `r` onto `dst` (the mask's size) in a colour at `alpha`, and clear it there.
static void cov_blend(uint32_t *dst, Cover *m, Rect r, uint32_t color, unsigned alpha) {
  r = rect_meet(r, (Rect){ 0, 0, m->w, m->h });
  for (int y = r.y0; y < r.y1; y++) for (int x = r.x0; x < r.x1; x++) {
    size_t i = (size_t)y * m->w + x;
    if (m->px[i]) { dst[i] = over(premul(color, m->px[i] * alpha / 255), dst[i]); m->px[i] = 0; }
  }
}

// Draws row r's marks into box c: the icon into `glyph`, everything with a colour of its own into `deco`.
static void draw_row(int r, uint32_t *deco, Cover *glyph, Rect c) {
  static const char *ICON[NROWS] = { [R_MARKER] = "pen", [R_NIB] = "chisel", [R_HL] = "highlighter", [R_ERASER] = "eraser",
    [R_UNDO] = "undo-2", [R_REDO] = "redo-2", [R_PAPER] = "grip", [R_CLEAR] = "trash-2", [R_SETTINGS] = "sliders-horizontal", [R_SNIP] = "scissors", [R_HIDE] = "mouse-pointer-2", [R_CLOSE] = "x" };
  float cx = (c.x0 + c.x1) / 2.0f, cy = (c.y0 + c.y1) / 2.0f;
  if (r == R_GRIP) {
    for (int i = -2; i <= 2; i++) {
      mask_disc(&M.cov, cx + i * 6 * UI, cy, 1.45 * UI, c);
      fill_cov(deco, c, BAR_FG, DIM_A);
    }
  } else if (is_sep(r)) {
    for (int y = c.y0 + px(4); y < c.y0 + px(4) + (px(1) > 0 ? px(1) : 1); y++)
      for (int x = c.x0 + px(5); x < c.x1 - px(5); x++) deco[(size_t)y * M.ww + x] = premul(0, SEP_A);
  } else if (is_swatch(r)) {
    if (S.tool >= ERASER) return;
    uint32_t col = pens[S.tool].colors[r - R_C0];
    float k = (float)UI;
    if (row_on(r)) { mask_disc(&M.cov, cx, cy, 13 * k, c); fill_cov(deco, c, ACCENT, 255); mask_disc(&M.cov, cx, cy, 11 * k, c); fill_cov(deco, c, BAR, 255); }
    mask_disc(&M.cov, cx, cy, 9 * k, c); fill_cov(deco, c, col, 255);
    mask_ring(&M.cov, cx, cy, 7.5f * k, 9 * k, c); fill_cov(deco, c, 0, RING_A);
  } else if (ICON[r]) {
    float k = (float)UI, top = c.y0 + (c.y1 - c.y0 - 20 * k) / 2.0f - (is_pen(r) ? 2 * k : 0); // a pen's icon sits 2px up, over its colour
    icon_stroke(glyph, r == R_MARKER && fountain ? "pen-tool" : ICON[r], cx - 10 * k, top, 20 * k, 1.75f, c);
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
// (box-shadow: 0 2px 6px rgba(16,38,53,.16), 0 8px 24px rgba(16,38,53,.22)). Drawn once for each layout.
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
        float a = 0.16f * near[i], b = 0.22f * far[i];
        bg[i] = premul(0x102635, (unsigned)lroundf(fminf(1, a + b * (1 - a)) * 255));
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
  Rect c = row_shown(r, (int)lround(bar_height()));
  mark_menu_rows(c.y0, c.y1);
}

// Pre-draws the icons, when what they show has changed.
static void render_icons(void) {
  int key[11] = { S.tool, S.paper, S.nops - S.undone > 0, S.undone > 0, (int)pens[0].color, (int)pens[1].color, (int)pens[2].color, panel_is_open(), px(100), Z.view != NULL, fountain };
  if (!memcmp(key, M.key, sizeof key)) return;
  int relayout = key[0] != M.key[0] && (key[0] == ERASER || M.key[0] == ERASER || M.key[0] < 0);
  memcpy(M.key, key, sizeof key);
  if (relayout) { layout_menu(S.tool); render_bar(); }
  size_t n = (size_t)M.ww * M.wh;
  memset(M.deco, 0, n * 4);
  memset(M.glyph.px, 0, n);
  for (int r = 0; r < NROWS; r++) if (M.row_h[r]) draw_row(r, M.deco, &M.glyph, row_rect(r));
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
  int armed = r == R_CLOSE && S.close_armed > 0; // pressed once: red, waiting for the second press
  // background: --bar-on while on, the hover tint otherwise (none on the current pen: its highlight is under it)
  if (armed) { mask_roundrect(&M.cov, c.x0, c.y0, c.x1, c.y1, CELL_RADIUS, clip); fill_cov(M.px, clip, 0xd1361d, a); }
  else if (row_on(r) && !is_swatch(r)) { mask_roundrect(&M.cov, c.x0, c.y0, c.x1, c.y1, CELL_RADIUS, clip); fill_cov(M.px, clip, BAR_ON, a); }
  else if (hov && !row_selected(r)) { mask_roundrect(&M.cov, c.x0, c.y0, c.x1, c.y1, CELL_RADIUS, clip); fill_cov(M.px, clip, 0, HOVER_A * hov / 255 * a / 255); }
  if (r == M.tapped && M.tap > 0 && !armed) {
    float inset = 3 * UI * (1 - M.tap);
    mask_roundrect(&M.cov, c.x0 + inset, c.y0 + inset, c.x1 - inset, c.y1 - inset, CELL_RADIUS, clip);
    fill_cov(M.px, clip, ACCENT, (unsigned)(a * 0.23 * M.tap));
  }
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
        uint32_t ic = armed ? premul(0xffffff, g[x]) : mix(premul(BAR_FG, g[x] * base / 255), premul(BAR_FG, g[x]), lit);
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
  unsigned rows = (unsigned)lround(M.rows_a * 255);
  for (int y = y0; y < y1; y++) {
    uint32_t *d = M.px + (size_t)y * M.ww;
    if (y >= H) { memset(d, 0, (size_t)M.ww * 4); continue; }
    int src = y < H - tail ? y : full - (H - y);
    memcpy(d, M.bg + (size_t)src * M.ww, (size_t)M.ww * 4);
  }
  Rect bar = { M.m, M.m, M.m + BAR_W, M.m + h - INSET }; // what rows can show in: the bar, less its bottom padding
  bar = rect_meet(bar, band);
  int dy = bottom_dy(h);
  // the rows between the pens and the last line fold away under it as it rises
  Rect mid = rect_meet(bar, (Rect){ M.m, M.m, M.m + BAR_W, M.m + M.row_y[R_SNIP] + dy });
  // the current pen's highlight, sliding between pens (.tool-glide); not in the short menu
  if (S.tool <= ERASER && rows) {
    float x0 = (float)(M.m + M.sel_x), y0 = (float)(M.m + M.sel_y);
    Rect cell = rect_meet(rect_around(x0, y0, x0 + COL_W, y0 + TOOL_H, 0), bar);
    mask_roundrect(&M.cov, x0, y0, x0 + COL_W, y0 + TOOL_H, CELL_RADIUS, cell);
    fill_cov(M.px, cell, BAR_TOOL, rows);
  }
  for (int r = 0; r < NROWS; r++) {
    if (!M.row_h[r]) continue;
    // Reveal pairs together, with a short lead for the colours nearest the pens.
    double lag = reduced_motion ? 0 : 0.24 * M.row_y[r] / M.full_h;
    unsigned a = row_in_short(r) ? 255 : (unsigned)lround(255 * fmax(0, (M.rows_a - lag) / (1 - lag)));
    if (!a) continue;
    if (row_at_bottom(r)) paint_row(r, row_shown(r, h), bar, a, M.deco, &M.glyph, dy);
    else paint_row(r, row_rect(r), row_in_short(r) ? bar : mid, a, M.deco, &M.glyph, 0);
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
    Rect c = row_shown(r, h);
    if (x >= c.x0 && x < c.x1 && y >= c.y0 && y < c.y1) return r;
  }
  return -1;
}

// The pointer moved over the menu (or left it: r = -1): light up the button under it.
// ---- Tooltips: a button's name beside the menu, once the pointer rests on it ----

#define TIP_DELAY 500 // ms resting on a button before its name shows
static struct {
  Window win; XImage *img; uint32_t *px; int ww, wh;
  int row, shown;  // the button it's for (-1: none), and whether it's up
  double due;      // when it's to show
} B = { .row = -1 };

// What each button is called, as { English, Turkish }, with its key.
static const char *row_name(int r) {
  if (r == R_MARKER && fountain) return L("Fountain pen", "Dolma kalem");
  static const char *N[NROWS][2] = {
    // no keys named: the classrooms it's for have no keyboard (the keys still work where there is one)
    [R_MARKER] = { "Marker", "Kalem" }, [R_NIB] = { "Calligraphy nib", "Hat kalemi" },
    [R_HL] = { "Highlighter", "Fosforlu kalem" }, [R_ERASER] = { "Eraser", "Silgi" },
    [R_UNDO] = { "Undo", "Geri al" }, [R_REDO] = { "Redo", "Yinele" },
    [R_PAPER] = { "White page with dots", "Noktalı beyaz sayfa" }, [R_CLEAR] = { "Clear the drawing (Undo brings it back)", "Çizimi temizle (Geri al geri getirir)" },
    [R_SETTINGS] = { "Pen settings", "Kalem ayarları" }, [R_HIDE] = { "Stop drawing, to use your apps", "Çizimi durdur, uygulamaları kullan" },
    [R_SNIP] = { "Snip: copy a part of the screen", "Ekran alıntısı: ekranın bir parçasını kopyala" },
    [R_CLOSE] = { "Close Mathboard", "Mathboard'u kapat" },
  };
  if (r == R_SNIP && Z.view) return L("Back to the screen", "Ekrana dön"); // the snip is shown enlarged
  return r >= 0 && r < NROWS && N[r][0] ? N[r][TR] : NULL;
}

static void tip_hide(void) {
  if (B.shown) XUnmapWindow(S.dpy, B.win);
  B.shown = 0;
}

static void arm_close(int on);

static void set_hover(int r) {
  if (!row_hoverable(r)) r = -1;
  if (r == M.hovered) return;
  int old = M.hovered;
  M.hovered = r;
  if (old >= 0) animate(&M.hover[old], 0, is_swatch(old) ? 150 : 120, 0, is_swatch(old) ? EASE_OUT_CSS : EASE_CSS, NULL);
  if (r >= 0) animate(&M.hover[r], 1, is_swatch(r) ? 150 : 120, 0, is_swatch(r) ? EASE_OUT_CSS : EASE_CSS, NULL);
  if (S.close_armed) return; // its warning stays put
  tip_hide();
  B.row = r >= 0 && row_name(r) ? r : -1; // its name shows once the pointer has rested on it
  B.due = now_ms() + TIP_DELAY;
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

static int ui_chosen; // the menu size was set (and saved); else it follows the desktop's scale
static int first_run; // no settings saved yet: the first time it runs here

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
    const InkLook *l = i == MARKER && fountain ? &alternate : &pens[i].look;
    fprintf(f, "%s-color=#%06x\n%s-size=%g\n%s-stabiliser=%g\n", TOOL_NAMES[i], (unsigned)pens[i].color, TOOL_NAMES[i], l->size, TOOL_NAMES[i], l->stabilizer);
    if (l->nib) fprintf(f, "%s-nib-angle=%g\n", TOOL_NAMES[i], l->nibAngle);
    if (i == MARKER) fprintf(f, "marker-sharp-ends=%d\n", l->taperStart > 0 || l->taperEnd > 0);
  }
  const InkLook *fp = fountain ? &pens[MARKER].look : &alternate;
  fprintf(f, "pen-icons=2\nfountain=%d\nfountain-size=%g\nfountain-stabilisation=%g\n", fountain, fp->size, fp->stabilizer);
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
  int use_fountain = 1, old_icons = 1, had_fountain = 0;
  alternate = fountain_default;
  char path[600], line[128];
  config_path(path, sizeof path, SAVED_SETTINGS);
  FILE *f = fopen(path, "r");
  if (!f) { first_run = 1; swap_pen_style(); return; }
  while (fgets(line, sizeof line, f)) {
    char *v = strchr(line, '=');
    if (!v) continue;
    *v++ = 0;
    v[strcspn(v, "\r\n")] = 0;
    if (!strcmp(line, "tool")) { for (int i = 0; i < 4; i++) if (!strcmp(v, TOOL_NAMES[i])) S.tool = i; }
    else if (!strcmp(line, "pen-icons")) old_icons = 0;
    else if (!strcmp(line, "fountain")) { had_fountain = 1; use_fountain = strcmp(v, "0") != 0; }
    else if (!strcmp(line, "fountain-size")) { double d; if (parse_number(v, 1, 40, &d)) alternate.size = d; }
    else if (!strcmp(line, "fountain-stabilisation")) { double d; if (parse_number(v, 0, 100, &d)) alternate.stabilizer = d; }
    else if (!strcmp(line, "paper")) { if (!strcmp(v, "0") || !strcmp(v, "1")) S.paper = v[0] == '1'; }
    else if (!strcmp(line, "fill-shapes")) { if (!strcmp(v, "0") || !strcmp(v, "1")) S.fill = v[0] == '1'; }
    else if (!strcmp(line, "show-string")) { if (!strcmp(v, "0") || !strcmp(v, "1")) S.show_string = v[0] == '1'; }
    else if (!strcmp(line, "highlighter-straight")) { if (!strcmp(v, "0") || !strcmp(v, "1")) pens[HIGHLIGHTER].straight = v[0] == '1'; }
    else if (!strcmp(line, "erase-highlighter-only")) { if (!strcmp(v, "0") || !strcmp(v, "1")) S.erase_hl_only = v[0] == '1'; }
    else if (!strcmp(line, "marker-sharp-ends")) {
      if (!strcmp(v, "0")) pens[MARKER].look.taperStart = pens[MARKER].look.taperEnd = 0;
    } else if (!strcmp(line, "eraser-size")) { double d; if (parse_number(v, 2, 600, &d)) S.eraser_r = d / 2; } // Mathboard's range
    else if (!strcmp(line, "menu-size")) { double d; if (parse_number(v, 100, 200, &d)) { UI = d / 100; ui_chosen = 1; } }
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
  // The old fountain icon selected the broad nib. Follow that icon once
  // when upgrading from the first fountain build, keeping the ink colour.
  if (old_icons && had_fountain && use_fountain && S.tool == NIB) {
    S.tool = MARKER;
    pens[MARKER].color = pens[NIB].color;
    if (alternate.size == 8) alternate.size = fountain_default.size;
  }
  if (use_fountain) swap_pen_style();
}

// The board goes to the monitor the menu was put down on, with the ink as it was.
static void show_board(void);
static void set_states(void);
static void resize_to(int w, int h);
static void zoom_render(void);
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

// A colour channel of an image's pixel, 0-255, by its mask.
static uint32_t channel(unsigned long p, unsigned long mask) {
  if (!mask) return 0;
  int shift = 0;
  while (!(mask >> shift & 1)) shift++;
  unsigned long v = (p & mask) >> shift, max = mask >> shift;
  return (uint32_t)((v * 255 + max / 2) / max);
}

// The screen's pixels in a rectangle, at full resolution, as 0xffRRGGBB w apart; 0 if it can't be read.
static int read_screen(uint32_t *dst, int x, int y, int w, int h) {
  XImage *im = XGetImage(S.dpy, S.root, x, y, w, h, AllPlanes, ZPixmap);
  if (!im) return 0;
  const uint16_t one = 1;
  int native = im->bits_per_pixel == 32 && im->red_mask == 0xff0000 && im->green_mask == 0xff00 && im->blue_mask == 0xff &&
               im->byte_order == (*(const uint8_t *)&one ? LSBFirst : MSBFirst); // the usual case: copy rows straight
  for (int yy = 0; yy < h; yy++) {
    uint32_t *d = dst + (size_t)yy * w;
    if (native) {
      const uint32_t *s = (const uint32_t *)(im->data + (size_t)yy * im->bytes_per_line);
      for (int xx = 0; xx < w; xx++) d[xx] = 0xff000000u | s[xx];
    } else {
      for (int xx = 0; xx < w; xx++) {
        unsigned long p = XGetPixel(im, xx, yy);
        d[xx] = 0xff000000u | channel(p, im->red_mask) << 16 | channel(p, im->green_mask) << 8 | channel(p, im->blue_mask);
      }
    }
  }
  XDestroyImage(im);
  return 1;
}

static void grab_backdrop(void) {
  // Without a compositor the board can't be see-through, so it shows a picture of the screen instead.
  if (S.compositor) return;
  if (!read_screen(S.bg, S.win_x, S.win_y, S.W, S.H)) { // some servers won't show the screen (XWayland): draw on a blank page instead of black
    for (size_t i = 0; i < (size_t)S.W * S.H; i++) S.bg[i] = 0xff000000u | PAPER;
    S.backdrop_failed = 1;
  }
}

static void hide_board(void) {
  if (S.drawing || S.snip.on) return; // turned back on meanwhile, or showing a snip
  if (S.mapped || !S.unmap_expected) { S.unmap_expected = 1; XUnmapWindow(S.dpy, S.win); }
  XSetInputFocus(S.dpy, PointerRoot, RevertToPointerRoot, CurrentTime); // typing goes to the apps again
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

static void snip_end(void);
static void zoom_close(void);

// Stopping drawing folds the menu to its pens while the ink fades, then hides the board; starting
// again unfolds it while the ink fades back in (Mathboard's foldScreen and unfoldScreen).
static void set_drawing(int on) {
  if (S.snip.on) snip_end();
  if (on == S.drawing) return;
  arm_close(0); tip_hide(); B.row = -1;
  settle();
  set_hover(-1); // the rows change under the pointer
  if (!on) { panel_close(); zoom_close(); } // the enlarged snip goes with the board
  S.drawing = on;
  if (on) {
    if (!S.mapped) show_board();
    else XSetInputFocus(S.dpy, S.win, RevertToParent, CurrentTime);
    animate(&S.board_opacity, 1, 220, 0, EASE_OUT, NULL);
    animate(&M.fold, 0, 280, 0, EASE_OUT, NULL);
    animate(&M.rows_a, 1, 230, 35, EASE_OUT_CSS, NULL);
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
static void set_fill(int on) { S.fill = on; P.dirty = 1; save_settings(); }

static void snip_start(void);

static void press_row(int r) {
  if (r >= R_MARKER && r <= R_ERASER) pick_tool(r - R_MARKER);
  else if (r >= R_C0 && r <= R_C3 && S.tool < 3) { pens[S.tool].color = pens[S.tool].colors[r - R_C0]; render_icons(); save_settings(); }
  else if (r == R_UNDO) undo();
  else if (r == R_REDO) redo();
  else if (r == R_PAPER) { S.paper = !S.paper; render_icons(); mark(full_rect()); save_settings(); }
  else if (r == R_CLEAR) clear_all();
  else if (r == R_SETTINGS) panel_toggle(S.tool, R_SETTINGS);
  else if (r == R_SNIP) { if (Z.view) zoom_close(); else snip_start(); } // lit while a snip is shown: back
  else if (r == R_HIDE) set_drawing(0);
  else if (r == R_CLOSE) { if (S.close_armed) S.running = 0; else arm_close(1); }
}

static void menu_press(double wx, double wy, double rx, double ry, double t, int touch, long id, int button) {
  settle();
  int r = menu_row_at(wx, wy);
  if (r != R_CLOSE) arm_close(0); // anything else: Close isn't waiting any more
  tip_hide(); B.row = -1;          // and a name that showed goes until the pointer rests on a button again
  if (r < 0) return;
  if (!reduced_motion && row_hoverable(r) && (button == 1 || (button == 3 && is_pen(r)))) {
    if (M.tap > 0) mark_menu_row(M.tapped);
    M.tapped = r; M.tap = 1;
    animate(&M.tap, 0, 240, 0, EASE_OUT_CSS, NULL);
  }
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

// ---- Tooltips: their window; Close asking for a second press ----

// A small window of our own above everything (tooltips and messages), taking no keyboard.
static Window make_popup(const char *name) {
  XSetWindowAttributes wa = { 0 };
  wa.colormap = S.cmap; wa.border_pixel = 0; wa.background_pixel = 0; wa.override_redirect = True;
  wa.event_mask = ExposureMask | VisibilityChangeMask;
  Window w = XCreateWindow(S.dpy, S.root, 0, 0, 1, 1, 0, S.depth, InputOutput, S.visual,
                           CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect | CWEventMask, &wa);
  XStoreName(S.dpy, w, name);
  XDefineCursor(S.dpy, w, XCreateFontCursor(S.dpy, XC_left_ptr));
  XRectangle none = { 0, 0, 0, 0 }; // clicks go through it
  XShapeCombineRectangles(S.dpy, w, ShapeInput, 0, 0, &none, 0, ShapeSet, Unsorted);
  return w;
}

// Shows `text` beside menu row r: to the menu's right if there's room on its monitor, else to its left. `warn`: red.
static void tip_show(int r, const char *text, int warn) {
  if (!text || !M.row_h[r]) return;
  float k = (float)UI, fs = 13 * k, padx = 10 * k;
  float tw = text_draw(NULL, text, 0, 0, 0, fs, warn, (Rect){ 0 });
  if (tw <= 0) return; // no font
  int w = (int)ceilf(tw + 2 * padx), h = px(28);
  if (!B.win) B.win = make_popup("Mathboard Overlay tooltip");
  if (w != B.ww || h != B.wh) {
    if (B.img) { B.img->data = NULL; XDestroyImage(B.img); }
    free(B.px);
    B.ww = w; B.wh = h;
    B.px = xalloc((size_t)w * h * 4);
    B.img = XCreateImage(S.dpy, S.visual, S.depth, ZPixmap, 0, (char *)B.px, w, h, 32, 0);
  }
  memset(B.px, 0, (size_t)w * h * 4);
  Cover c = { xalloc((size_t)w * h), w, h };
  Rect all = { 0, 0, w, h };
  mask_roundrect(&c, 0, 0, (float)w, (float)h, 7 * k, all); cov_blend(B.px, &c, all, warn ? 0xd1361d : 0x1f2328, warn ? 255 : 240);
  text_draw(&c, text, padx, 0, (float)h, fs, warn, all); cov_blend(B.px, &c, all, 0xffffff, 255);
  free(c.px);
  if (!S.argb) { XRectangle rect = { 0, 0, (unsigned short)w, (unsigned short)h }; XShapeCombineRectangles(S.dpy, B.win, ShapeBounding, 0, 0, &rect, 1, ShapeSet, Unsorted); }
  Rect row = row_shown(r, (int)lround(bar_height()));
  Mon *mon = &mons[monitor_at(M.x + BAR_W / 2, M.y + INSET)];
  int x = M.x + BAR_W + px(8), y = M.y - M.m + (row.y0 + row.y1) / 2 - h / 2;
  if (x + w > mon->x + mon->w) x = M.x - px(8) - w;
  XMoveResizeWindow(S.dpy, B.win, x, y, w, h);
  XMapRaised(S.dpy, B.win);
  XPutImage(S.dpy, B.win, S.gc, B.img, 0, 0, 0, 0, w, h);
  B.shown = 1; B.row = r;
}

// Close was pressed once: it goes red and says to press again; a second press within 3 s closes.
static void arm_close(int on) {
  if (!on == !S.close_armed) return;
  S.close_armed = on ? now_ms() + 3000 : 0;
  mark_menu_row(R_CLOSE);
  if (on) tip_show(R_CLOSE, L("Click again to close", "Kapatmak için tekrar tıklayın"), 1);
  else if (B.row == R_CLOSE) { tip_hide(); B.row = -1; }
}

// ---- Toasts: a short message at the bottom of the board's screen, with a button ----

static struct {
  Window win; XImage *img; uint32_t *px; Cover cov; int ww, wh, x, y; // x, y: where it is on the screen
  int open; double shown, until; // shown: animated 0 .. 1
  Rect button; char folder[800];  // the button opens this folder
} T;

static void toast_opacity(void) {
  if (!S.compositor || !T.win) return;
  unsigned long v = (unsigned long)(fmax(0, fmin(1, T.shown)) * 0xffffffffu);
  XChangeProperty(S.dpy, T.win, S.a_opacity, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&v, 1);
}
static void toast_hidden(void) { if (!T.open && T.win) XUnmapWindow(S.dpy, T.win); }
static void toast_hide(void) {
  if (!T.open) return;
  T.open = 0;
  if (S.compositor) animate(&T.shown, 0, 160, 0, EASE_IN_CSS, toast_hidden);
  else toast_hidden();
}
static void toast_hide_now(void) { T.open = 0; stop_anim(&T.shown); T.shown = 0; toast_hidden(); }

static void select_input(Window w);

// Shows `title` (and `sub` under it, if any) at the bottom of the board's screen, with a tick (kind 1: done), a
// cross (0: a problem) or a pointer (2: a hint); with `folder`, an "Open folder" button opens it. It goes by
// itself after a few seconds, or when clicked.
static void toast_show(int kind, const char *title, const char *sub, const char *folder) {
  float k = (float)UI, pad = 16 * k, icon = 28 * k, gap = 12 * k, lh1 = 21 * k, lh2 = 19 * k;
  const char *btn = folder ? L("Open folder", "Klasörü aç") : NULL;
  float w1 = text_draw(NULL, title, 0, 0, 0, 15 * k, 1, (Rect){ 0 }), w2 = sub ? text_draw(NULL, sub, 0, 0, 0, 13.5f * k, 0, (Rect){ 0 }) : 0;
  float wb = btn ? text_draw(NULL, btn, 0, 0, 0, 14 * k, 1, (Rect){ 0 }) + 28 * k : 0;
  int w = (int)ceilf(pad + icon + gap + fmaxf(w1, w2) + (btn ? 1.5f * gap + wb : 0) + pad);
  int h = (int)ceilf(14 * k + lh1 + (sub ? 2 * k + lh2 : 0) + 14 * k);
  if (!T.win) {
    XSetWindowAttributes wa = { 0 };
    wa.colormap = S.cmap; wa.border_pixel = 0; wa.background_pixel = 0; wa.override_redirect = True;
    wa.event_mask = ExposureMask | VisibilityChangeMask;
    T.win = XCreateWindow(S.dpy, S.root, 0, 0, 1, 1, 0, S.depth, InputOutput, S.visual,
                          CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect | CWEventMask, &wa);
    XStoreName(S.dpy, T.win, "Mathboard Overlay message");
    XDefineCursor(S.dpy, T.win, XCreateFontCursor(S.dpy, XC_left_ptr));
    select_input(T.win);
  }
  if (w != T.ww || h != T.wh) {
    if (T.img) { T.img->data = NULL; XDestroyImage(T.img); }
    free(T.px); free(T.cov.px);
    T.ww = w; T.wh = h;
    T.px = xalloc((size_t)w * h * 4); T.cov = (Cover){ xalloc((size_t)w * h), w, h };
    T.img = XCreateImage(S.dpy, S.visual, S.depth, ZPixmap, 0, (char *)T.px, w, h, 32, 0);
  }
  Rect all = { 0, 0, w, h };
  memset(T.px, 0, (size_t)w * h * 4);
  mask_roundrect(&T.cov, 0, 0, (float)w, (float)h, 12 * k, all); cov_blend(T.px, &T.cov, all, 0x24262b, 246);
  float cy = h / 2.0f, ix = pad + icon / 2;
  mask_disc(&T.cov, ix, cy, icon / 2, all); cov_blend(T.px, &T.cov, all, kind == 1 ? 0x2a9d4b : kind == 2 ? 0x1d5fd1 : 0xd1361d, 255);
  icon_stroke(&T.cov, kind == 1 ? "check" : kind == 2 ? "mouse-pointer-2" : "x", ix - 9 * k, cy - 9 * k, 18 * k, kind == 2 ? 2.2f : 3, all);
  cov_blend(T.px, &T.cov, all, 0xffffff, 255);
  float tx = pad + icon + gap, ty = 14 * k;
  text_draw(&T.cov, title, tx, ty, lh1, 15 * k, 1, all); cov_blend(T.px, &T.cov, all, 0xffffff, 255);
  if (sub) { text_draw(&T.cov, sub, tx, ty + lh1 + 2 * k, lh2, 13.5f * k, 0, all); cov_blend(T.px, &T.cov, all, 0xc9ccd2, 255); }
  T.button = (Rect){ 0, 0, 0, 0 };
  T.folder[0] = 0;
  if (btn) {
    float bx = w - pad - wb, bh = 34 * k, by = (h - bh) / 2;
    T.button = (Rect){ (int)bx, (int)by, (int)ceilf(bx + wb), (int)ceilf(by + bh) };
    mask_roundrect(&T.cov, bx, by, bx + wb, by + bh, 8 * k, all); cov_blend(T.px, &T.cov, all, 0xffffff, 40);
    text_draw(&T.cov, btn, bx + 14 * k, by, bh, 14 * k, 1, all); cov_blend(T.px, &T.cov, all, 0xffffff, 255);
    snprintf(T.folder, sizeof T.folder, "%s", folder);
  }
  if (!S.argb) { // without a compositor the window is cut to the rounded card
    XRectangle rs[4] = { { (short)(6 * k), 0, (unsigned short)(w - 12 * k), (unsigned short)h }, { 0, (short)(6 * k), (unsigned short)w, (unsigned short)(h - 12 * k) },
                         { (short)(2 * k), (short)(2 * k), (unsigned short)(w - 4 * k), (unsigned short)(h - 4 * k) } };
    XShapeCombineRectangles(S.dpy, T.win, ShapeBounding, 0, 0, rs, 3, ShapeSet, Unsorted);
  }
  Mon *mon = &mons[board_monitor()];
  T.x = mon->x + (mon->w - w) / 2; T.y = mon->y + mon->h - h - px(40);
  XMoveResizeWindow(S.dpy, T.win, T.x, T.y, w, h);
  if (!T.open) { T.shown = S.compositor ? 0 : 1; stop_anim(&T.shown); toast_opacity(); }
  T.open = 1;
  XMapRaised(S.dpy, T.win);
  XPutImage(S.dpy, T.win, S.gc, T.img, 0, 0, 0, 0, w, h);
  if (S.compositor) animate(&T.shown, 1, 180, 0, EASE_OUT, NULL);
  T.until = now_ms() + (kind == 2 ? 12000 : folder ? 7000 : 5000);
}

static void toast_paint(void) { if (T.open && T.img) XPutImage(S.dpy, T.win, S.gc, T.img, 0, 0, 0, 0, T.ww, T.wh); }

// Opens a folder in the file manager, without waiting for it.
static void open_folder(const char *dir) {
  pid_t pid = fork();
  if (pid == 0) {
    if (fork() == 0) {
      setsid();
      int fd = open("/dev/null", O_RDWR);
      if (fd >= 0) { dup2(fd, 0); dup2(fd, 1); dup2(fd, 2); }
      execlp("xdg-open", "xdg-open", dir, (char *)NULL);
      _exit(127);
    }
    _exit(0);
  }
  if (pid > 0) waitpid(pid, NULL, 0);
}

static void set_drawing(int on);
static void toast_press(double x, double y) {
  if (x >= T.button.x0 && x < T.button.x1 && y >= T.button.y0 && y < T.button.y1 && T.folder[0]) {
    if (S.drawing) set_drawing(0); // the board would cover the folder and take its clicks
    open_folder(T.folder);
  }
  toast_hide();
}

// ---- The clipboard: a snip is put on it as a PNG ----

// The biggest picture that can be handed over in one go (a property set in one request).
static size_t clip_max(void) {
  long m = XExtendedMaxRequestSize(S.dpy);
  if (!m) m = XMaxRequestSize(S.dpy);
  return (size_t)m * 4 - 4096;
}

static Bool is_stamp(Display *d, XEvent *e, XPointer arg) {
  (void)d;
  return e->type == PropertyNotify && e->xproperty.window == S.win && e->xproperty.atom == *(Atom *)arg;
}
// The X server's time now: from the PropertyNotify of an empty change to one of our properties. (The clipboard
// can't be taken with a time older than its last owner's; on Wayland that may be newer than our last click.)
static Time server_time(void) {
  Atom a = XInternAtom(S.dpy, "_MATHBOARD_TIME", False);
  XChangeProperty(S.dpy, S.win, a, XA_STRING, 8, PropModeAppend, (unsigned char *)"", 0);
  XEvent ev;
  XIfEvent(S.dpy, &ev, is_stamp, (XPointer)&a);
  return ev.xproperty.time;
}

// Takes the clipboard for `png` (which it keeps): 1 if it did, 0 if it couldn't, -1 if `png` is too big for it.
static int clipboard_take(uint8_t *png, size_t n) {
  free(S.clip.data); S.clip.data = NULL; S.clip.n = 0;
  if (n > clip_max()) { free(png); return -1; }
  S.clip.data = png; S.clip.n = n;
  S.clip.time = server_time();
  XSetSelectionOwner(S.dpy, S.a_clipboard, S.win, S.clip.time);
  return XGetSelectionOwner(S.dpy, S.a_clipboard) == S.win;
}

static Atom a_multiple, a_atom_pair;
// Puts what's on the clipboard as `target` into `prop` on window w; 0 if it has no such thing.
static int clip_convert(Window w, Atom target, Atom prop) {
  if (target == S.a_targets) {
    Atom t[] = { S.a_targets, S.a_timestamp, a_multiple, S.a_png };
    XChangeProperty(S.dpy, w, prop, XA_ATOM, 32, PropModeReplace, (unsigned char *)t, 4);
  } else if (target == S.a_timestamp) {
    long t = (long)S.clip.time;
    XChangeProperty(S.dpy, w, prop, XA_INTEGER, 32, PropModeReplace, (unsigned char *)&t, 1);
  } else if (target == S.a_png) {
    XChangeProperty(S.dpy, w, prop, S.a_png, 8, PropModeReplace, S.clip.data, (int)S.clip.n);
  } else return 0;
  return 1;
}

// Another program asks for what's on the clipboard (ICCCM: TARGETS, TIMESTAMP, MULTIPLE and image/png).
static void clipboard_request(XSelectionRequestEvent *rq) {
  XSelectionEvent re = { .type = SelectionNotify, .display = S.dpy, .requestor = rq->requestor, .selection = rq->selection,
                         .target = rq->target, .property = None, .time = rq->time };
  Atom prop = rq->property != None ? rq->property : rq->target; // old programs name no property
  if (rq->selection == S.a_clipboard && rq->owner == S.win && S.clip.data) {
    if (rq->target == a_multiple && rq->property != None) { // several at once: pairs of target and property
      unsigned long n = 0;
      long *pairs = get_longs(rq->requestor, rq->property, AnyPropertyType, &n);
      if (pairs) {
        for (unsigned long i = 0; i + 1 < n; i += 2) if (!clip_convert(rq->requestor, (Atom)pairs[i], (Atom)pairs[i + 1])) pairs[i + 1] = None;
        XChangeProperty(S.dpy, rq->requestor, rq->property, a_atom_pair, 32, PropModeReplace, (unsigned char *)pairs, (int)n);
        XFree(pairs);
        re.property = rq->property;
      }
    } else if (clip_convert(rq->requestor, rq->target, prop)) re.property = prop;
  }
  XSendEvent(S.dpy, rq->requestor, False, NoEventMask, (XEvent *)&re);
  XFlush(S.dpy);
}

// On closing, hands the snip to the clipboard manager if there is one, so it can still be pasted afterwards.
static void clipboard_handoff(void) {
  if (!S.clip.data || XGetSelectionOwner(S.dpy, S.a_clipboard) != S.win || XGetSelectionOwner(S.dpy, S.a_clip_manager) == None) return;
  Atom prop = XInternAtom(S.dpy, "_MATHBOARD_SAVE", False), t[] = { S.a_png };
  XChangeProperty(S.dpy, S.win, prop, XA_ATOM, 32, PropModeReplace, (unsigned char *)t, 1);
  XConvertSelection(S.dpy, S.a_clip_manager, S.a_save_targets, prop, S.win, S.clip.time);
  XFlush(S.dpy);
  for (double until = now_ms() + 1500; now_ms() < until;) {
    while (XPending(S.dpy)) {
      XEvent ev;
      XNextEvent(S.dpy, &ev);
      if (ev.type == SelectionNotify && ev.xselection.selection == S.a_clip_manager) return;
      if (ev.type == SelectionRequest) clipboard_request(&ev.xselectionrequest);
    }
    struct pollfd p = { ConnectionNumber(S.dpy), POLLIN, 0 };
    poll(&p, 1, 20);
  }
}

// ---- Snip: a part of the screen, kept as a picture ----
//
// Snip (the scissors) takes a still picture of the board's screen as it's shown, ink and all, less the menu, at
// the screen's full resolution. The board shows it dimmed; dragging over a part chooses it (a click takes all of
// it). That part is saved as a PNG in Pictures/Mathboard and put on the clipboard, and a message says so. It works
// with drawing off as well: then it's a picture of the apps.

static void handle_event(XEvent *ev);
static void pump(void);

// Puts what changed on the board on screen now, and waits until the X server has it.
static void present_now(void) {
  while (S.shm_busy) { XEvent ev; XNextEvent(S.dpy, &ev); handle_event(&ev); }
  present();
  XSync(S.dpy, False);
  while (S.shm_busy) { XEvent ev; XNextEvent(S.dpy, &ev); handle_event(&ev); }
}

// The hint at the top of the screen, drawn once into its own pixels.
static void snip_make_hint(void) {
  float k = (float)UI, fs = 17 * k, lh = 24 * k, pad = 20 * k, icon = 22 * k, gap = 10 * k;
  const char *what = L("Drag over the part you want, or tap to take the whole screen", "İstediğiniz yeri sürükleyerek seçin ya da tüm ekran için dokunun");
  const char *esc = L("Cancel", "Vazgeç"); // a button: there may be no keyboard for Esc
  float w1 = text_draw(NULL, what, 0, 0, 0, fs, 1, (Rect){ 0 }), w2 = text_draw(NULL, esc, 0, 0, 0, fs, 1, (Rect){ 0 });
  float inset = 6 * k, bpad = 16 * k, bicon = 16 * k, bw = bpad + bicon + gap * 0.8f + w2 + bpad;
  int w = (int)ceilf(pad + icon + gap + w1 + 2 * gap + bw + inset), h = (int)ceilf(lh + 28 * k);
  if (w > S.W) w = S.W;
  uint32_t *buf = xalloc((size_t)w * h * 4);
  Cover c = { xalloc((size_t)w * h), w, h };
  Rect all = { 0, 0, w, h };
  mask_roundrect(&c, 0, 0, (float)w, (float)h, h / 2.0f, all); cov_blend(buf, &c, all, 0x1f2328, 235);
  icon_stroke(&c, "scissors", pad, (h - icon) / 2, icon, 2, all); cov_blend(buf, &c, all, 0xffffff, 255);
  float x = pad + icon + gap;
  text_draw(&c, what, x, (h - lh) / 2, lh, fs, 1, all); cov_blend(buf, &c, all, 0xffffff, 255);
  // the Cancel button, a lighter pill at the end
  float bx = w - inset - bw, by = inset, bh = h - 2 * inset;
  mask_roundrect(&c, bx, by, bx + bw, by + bh, bh / 2, all); cov_blend(buf, &c, all, 0xffffff, 70);
  icon_stroke(&c, "x", bx + bpad, (h - bicon) / 2, bicon, 2.2f, all); cov_blend(buf, &c, all, 0xffffff, 255);
  text_draw(&c, esc, bx + bpad + bicon + gap * 0.8f, (h - lh) / 2, lh, fs, 1, all); cov_blend(buf, &c, all, 0xffffff, 255);
  free(c.px);
  free(S.snip.hint);
  S.snip.hint = buf; S.snip.hint_w = w; S.snip.hint_h = h;
  int x0 = (S.W - w) / 2, y0 = px(28);
  S.snip.hint_box = (Rect){ x0, y0, x0 + w, y0 + h };
  S.snip.cancel_box = (Rect){ x0 + (int)bx, y0, x0 + w, y0 + h }; // the whole height: easy to hit with a finger
}

// The board while snipping: the still picture, dimmed except the part chosen, which has a border; the hint until
// a part is being chosen; once taken, the part flashes white and fades back.
static void composite_snip(Rect r) {
  Rect sel = S.snip.sel;
  int choosing = S.snip.on == 1, have = !rect_empty(sel);
  unsigned flash = S.snip.on == 2 ? (unsigned)lround(fmax(0, fmin(1, S.snip.flash)) * 190) : 0;
  for (int y = r.y0; y < r.y1; y++) {
    uint32_t *out = S.fb + (size_t)y * S.W;
    const uint32_t *in = S.snip.shot + (size_t)y * S.W;
    int row_in = have && y >= sel.y0 && y < sel.y1;
    for (int x = r.x0; x < r.x1; x++) {
      uint32_t o = in[x];
      int inside = row_in && x >= sel.x0 && x < sel.x1;
      if (choosing && !inside) o = 0xff000000u | scale(o, 140);
      else if (flash && inside) o = over(premul(0xffffff, flash), o);
      out[x] = o;
    }
  }
  if (choosing && have) { // 2px of white just outside the part, then a faint dark line, so it shows on anything
    Rect ring = rect_meet((Rect){ sel.x0 - 3, sel.y0 - 3, sel.x1 + 3, sel.y1 + 3 }, r);
    for (int y = ring.y0; y < ring.y1; y++) for (int x = ring.x0; x < ring.x1; x++) {
      int d = 0;
      if (x < sel.x0) d = sel.x0 - x;
      if (x >= sel.x1 && x - sel.x1 + 1 > d) d = x - sel.x1 + 1;
      if (y < sel.y0 && sel.y0 - y > d) d = sel.y0 - y;
      if (y >= sel.y1 && y - sel.y1 + 1 > d) d = y - sel.y1 + 1;
      if (!d) continue;
      uint32_t *p = &S.fb[(size_t)y * S.W + x];
      *p = d <= 2 ? 0xffffffffu : over(premul(0, 120), *p);
    }
  }
  if (choosing && !S.snip.dragging && S.snip.hint) {
    Rect h = rect_meet(S.snip.hint_box, r);
    for (int y = h.y0; y < h.y1; y++) for (int x = h.x0; x < h.x1; x++) {
      uint32_t c = S.snip.hint[(size_t)(y - S.snip.hint_box.y0) * S.snip.hint_w + (x - S.snip.hint_box.x0)];
      if (c) S.fb[(size_t)y * S.W + x] = over(c, S.fb[(size_t)y * S.W + x]);
    }
  }
}

// The folder snips go in: Mathboard in the Pictures folder (XDG_PICTURES_DIR, "Resimler" on a Turkish system),
// else in the home folder. `where` gets how to name it in a message. 0 if it can't be made.
static int snips_folder(char *out, size_t n, char *where, size_t wn) {
  const char *home = getenv("HOME"), *xdg = getenv("XDG_CONFIG_HOME");
  if (!home) home = "/tmp";
  char pics[700] = "", cfg[600], line[700];
  if (xdg && *xdg) snprintf(cfg, sizeof cfg, "%s/user-dirs.dirs", xdg);
  else snprintf(cfg, sizeof cfg, "%s/.config/user-dirs.dirs", home);
  FILE *f = fopen(cfg, "r");
  if (f) {
    while (fgets(line, sizeof line, f)) {
      if (strncmp(line, "XDG_PICTURES_DIR=\"", 18)) continue;
      char *v = line + 18, *end = strchr(v, '"');
      if (end) *end = 0;
      if (!strncmp(v, "$HOME", 5)) snprintf(pics, sizeof pics, "%s%s", home, v + 5);
      else snprintf(pics, sizeof pics, "%s", v);
    }
    fclose(f);
  }
  struct stat st;
  if (!*pics || stat(pics, &st) || !S_ISDIR(st.st_mode)) {
    snprintf(pics, sizeof pics, "%s/Pictures", home);
    if (stat(pics, &st) || !S_ISDIR(st.st_mode)) snprintf(pics, sizeof pics, "%s", home);
  }
  snprintf(out, n, "%s/Mathboard", pics);
  mkdir(out, 0755);
  const char *base = strrchr(pics, '/');
  if (!strcmp(pics, home) || !base) snprintf(where, wn, "%s \xe2\x80\xba Mathboard", L("Home folder", "Ev klasörü"));
  else snprintf(where, wn, "%s \xe2\x80\xba Mathboard", base + 1);
  return stat(out, &st) == 0 && S_ISDIR(st.st_mode);
}

// Saves a PNG in the snips' folder, named by the time (never over another file); 0 if it couldn't.
static int save_snip(const uint8_t *png, size_t n, char *folder, size_t fn, char *where, size_t wn) {
  if (!snips_folder(folder, fn, where, wn)) return 0;
  time_t now = time(NULL);
  struct tm tm;
  localtime_r(&now, &tm);
  char stamp[64], path[1000];
  strftime(stamp, sizeof stamp, "%Y-%m-%d %H.%M.%S", &tm);
  for (int k = 1; k < 100; k++) {
    if (k == 1) snprintf(path, sizeof path, "%s/Mathboard %s.png", folder, stamp);
    else snprintf(path, sizeof path, "%s/Mathboard %s (%d).png", folder, stamp, k);
    FILE *f = fopen(path, "wbx");
    if (!f) continue; // there already is one (or it can't be written: the next try says the same)
    int ok = fwrite(png, 1, n, f) == n;
    if (fclose(f) || !ok) { remove(path); return 0; }
    return 1;
  }
  return 0;
}

static void snip_end(void);

// The chosen part from the drag, kept on the board; marks what changed.
static void snip_select(void) {
  Rect old = S.snip.sel;
  int x0 = (int)floor(fmin(S.snip.ax, S.snip.bx)), y0 = (int)floor(fmin(S.snip.ay, S.snip.by));
  int x1 = (int)ceil(fmax(S.snip.ax, S.snip.bx)), y1 = (int)ceil(fmax(S.snip.ay, S.snip.by));
  if (x1 <= x0) x1 = x0 + 1;
  if (y1 <= y0) y1 = y0 + 1;
  S.snip.sel = rect_meet((Rect){ x0, y0, x1, y1 }, full_rect());
  Rect a = rect_empty(old) ? old : (Rect){ old.x0 - 3, old.y0 - 3, old.x1 + 3, old.y1 + 3 };
  Rect b = rect_empty(S.snip.sel) ? S.snip.sel : (Rect){ S.snip.sel.x0 - 3, S.snip.sel.y0 - 3, S.snip.sel.x1 + 3, S.snip.sel.y1 + 3 };
  if (rect_empty(old)) mark(full_rect()); // the first part: everything else dims... it already is; the part clears
  else mark(rect_union(a, b));
}

static int read_file(const char *path, uint8_t **data, size_t *n);

// Keeps a snip (`png`, which it takes, of w x h): saved in the snips folder and put on the clipboard; a message says
// where.
static void snip_keep(uint8_t *png, size_t n, int w, int h) {
  char folder[800] = "", where[300] = "";
  int saved = png && save_snip(png, n, folder, sizeof folder, where, sizeof where);
  int took = png ? clipboard_take(png, n) : 0, copied = took == 1; // the clipboard keeps the PNG
  (void)w; (void)h;

  // No message when it worked: the snip, shown enlarged, says so. Only if it couldn't be kept at all.
  (void)folder; (void)where; (void)took;
  if (!saved && !copied) {
    toast_show(0, L("The snip couldn't be kept", "Ekran alıntısı alınamadı"), L("There may not be enough memory or disk space.", "Bellek ya da disk alanı yetmiyor olabilir."), NULL);
  }
}

// Takes the chosen part (or all of it, after a click): saved, put on the clipboard, then shown enlarged.
static void snip_take(void) {
  Rect sel = S.snip.sel;
  if (rect_empty(sel) || (sel.x1 - sel.x0 < 8 && sel.y1 - sel.y0 < 8)) sel = full_rect(); // a click: all of it
  S.snip.sel = sel; S.snip.on = 2; S.snip.dragging = 0;
  int w = sel.x1 - sel.x0, h = sel.y1 - sel.y0;
  size_t n = 0;
  uint8_t *png = png_encode(S.snip.shot + (size_t)sel.y0 * S.W + sel.x0, w, h, S.W, &n);
  snip_keep(png, n, w, h);
  free(S.snip.taken);
  S.snip.taken = xalloc((size_t)w * h * 4); S.snip.taken_w = w; S.snip.taken_h = h;
  for (int y = 0; y < h; y++) memcpy(S.snip.taken + (size_t)y * w, S.snip.shot + (size_t)(sel.y0 + y) * S.W + sel.x0, (size_t)w * 4);
  free(S.snip.taken_back); S.snip.taken_back = S.snip.shot; S.snip.shot = NULL; S.snip.taken_x = sel.x0; S.snip.taken_y = sel.y0; // the screen, kept to show round it
  snip_end(); // no flash or sound: the picture, enlarged, shows it was taken
}

// Whether the screen still shows a window's picture (premultiplied, ww x wh, its top left at x, y): more than half
// of its opaque pixels are there exactly. A compositor can take a while to take a window away after it's hidden.
static int still_shown(const uint32_t *pic, int ww, int wh, int x, int y) {
  if (!pic) return 0;
  Rect r = rect_meet((Rect){ x, y, x + ww, y + wh }, (Rect){ 0, 0, DisplayWidth(S.dpy, S.screen), DisplayHeight(S.dpy, S.screen) });
  if (rect_empty(r)) return 0;
  int w = r.x1 - r.x0, h = r.y1 - r.y0;
  uint32_t *got = xalloc((size_t)w * h * 4);
  long opaque = 0, same = 0;
  if (read_screen(got, r.x0, r.y0, w, h))
    for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++) {
      uint32_t c = pic[(size_t)(yy + r.y0 - y) * ww + (xx + r.x0 - x)];
      if (c >> 24 != 255) continue;
      opaque++;
      same += got[(size_t)yy * w + xx] == c;
    }
  free(got);
  return opaque > 0 && same * 2 > opaque;
}

// The snip's picture came: the board shows it, dimmed, to choose a part of.
static void snip_choose(uint32_t *shot) {
  S.snip.shot = shot; S.snip.on = 1;
  S.snip.sel = (Rect){ 0, 0, 0, 0 }; S.snip.dragging = 0;
  snip_make_hint();
  stop_anim(&S.board_opacity); S.board_opacity = 1; set_board_opacity();
  XDefineCursor(S.dpy, S.win, S.cur_draw);
  if (!S.mapped) { set_states(); XMapRaised(S.dpy, S.win); } // shown on MapNotify, which also gives it the keyboard
  else XSetInputFocus(S.dpy, S.win, RevertToParent, CurrentTime);
  mark(full_rect());
}

static void snip_failed(const char *title, const char *sub) {
  S.snip.was_drawing = S.drawing; // nothing to put back but the menu
  snip_end();
  toast_show(0, title, sub, NULL);
}

// Asks the desktop for the picture (Wayland, where the screen can't be read): first quietly, for the whole screen,
// to choose a part of here as on X11 (the first time, the desktop may ask once whether to allow it).
static void snip_ask_desktop(int interactive) {
  char parent[40] = "";
  if (S.mapped) snprintf(parent, sizeof parent, "x11:%lx", (unsigned long)S.win);
  if (!portal_shot_start(parent, interactive)) {
    snip_failed(L("Snips don't work on this desktop", "Ekran alıntısı bu masaüstünde çalışmıyor"),
                L("It doesn't offer screenshots to apps. On Pardus (X11) they work.", "Uygulamalara ekran görüntüsü vermiyor. Pardus'ta (X11) çalışır."));
    return;
  }
  S.snip.on = interactive ? 5 : 4; S.snip.asked_t = now_ms();
}

// The desktop's answer (called while waiting).
static void snip_desktop_answer(void) {
  if (S.snip.again_t) {
    if (now_ms() < S.snip.again_t) return;
    S.snip.again_t = 0;
    snip_ask_desktop(0);
    return;
  }
  char *path = NULL;
  int a = portal_shot_poll(&path);
  if (a == 0) {
    if (S.snip.on == 4 && now_ms() - S.snip.asked_t > 120000) { portal_shot_cancel(); snip_end(); } // nobody answered
    return;
  }
  if (a == -2) { snip_end(); return; } // cancelled
  if (a == -1) {
    if (S.snip.on == 4 && !S.mapped && !S.snip.fronted) {
      // GNOME asks whether to allow it only when the app asking is in front: the board comes in front (see-through,
      // drawing is off) and it's asked again
      S.snip.fronted = 1;
      stop_anim(&S.board_opacity); S.board_opacity = 0; set_board_opacity();
      set_states(); XMapRaised(S.dpy, S.win); // MapNotify gives it the keyboard, while a snip is on
      S.snip.again_t = now_ms() + 400;
      return;
    }
    if (S.snip.on == 4) snip_ask_desktop(1); // not allowed quietly: the desktop's own tool, where the user picks the part
    else snip_failed(L("The desktop didn't give a screenshot", "Masaüstü ekran görüntüsü vermedi"),
                     L("It may have been refused in its settings.", "Ayarlarında engellenmiş olabilir."));
    return;
  }
  // The picture, in a file the desktop just made for us: read, then removed (the snip is saved in our folder).
  if (S.snip.on == 4 && now_ms() - S.snip.asked_t > 1200 && !S.snip.asked_again) {
    // So long: the desktop asked whether to allow it (the first time), and its question may be in the picture.
    // Asked again once it has gone (quietly now).
    unlink(path); free(path);
    S.snip.asked_again = 1; S.snip.again_t = now_ms() + 600;
    return;
  }
  size_t n = 0;
  uint8_t *data = NULL;
  if (!read_file(path, &data, &n)) data = NULL;
  unlink(path);
  free(path);
  int pw = 0, ph = 0;
  uint32_t *pic = data ? png_decode(data, n, &pw, &ph) : NULL;
  if (!pic) {
    free(data);
    snip_failed(L("The screenshot couldn't be read", "Ekran görüntüsü okunamadı"), L("Try again.", "Tekrar deneyin."));
    return;
  }
  if (S.snip.on == 5) { // already the part the user chose, in the desktop's tool: kept as it is
    free(S.snip.taken); S.snip.taken = pic; S.snip.taken_w = pw; S.snip.taken_h = ph;
    S.snip.on = 2; S.snip.flash = 0;
    snip_keep(data, n, pw, ph); // the desktop's PNG as it is
    snip_end();
    return;
  }
  free(data);
  // The whole screen, perhaps at another scale than the X screen's: the board's part of it, at the board's size.
  double kx = (double)pw / DisplayWidth(S.dpy, S.screen), ky = (double)ph / DisplayHeight(S.dpy, S.screen);
  uint32_t *shot = xalloc((size_t)S.W * S.H * 4);
  for (int y = 0; y < S.H; y++) {
    int sy = (int)((S.win_y + y + 0.5) * ky);
    if (sy >= ph) sy = ph - 1;
    for (int x = 0; x < S.W; x++) {
      int sx = (int)((S.win_x + x + 0.5) * kx);
      if (sx >= pw) sx = pw - 1;
      shot[(size_t)y * S.W + x] = pic[(size_t)sy * pw + sx];
    }
  }
  free(pic);
  snip_choose(shot);
}

// Starts a snip: a still picture of the screen as it's shown, without the menu, to choose a part of.
static void snip_start(void) {
  if (S.snip.on) return;
  settle();
  panel_close();
  set_hover(-1);
  arm_close(0); tip_hide();
  S.snip.on = 3; // taking the picture: input waits
  S.snip.was_drawing = S.drawing; S.snip.asked_again = S.snip.fronted = 0; S.snip.again_t = 0;
  int toast_was = T.win && T.img && T.shown > 0;
  toast_hide_now();
  XUnmapWindow(S.dpy, M.win);
  if (P.win) { stop_anim(&P.shown); P.shown = 0; XUnmapWindow(S.dpy, P.win); }
  XSync(S.dpy, False);
  if (S.mapped) { mark(full_rect()); present_now(); } // what the menu covered, drawn again
  // The apps under the menu draw themselves again, and a compositor takes the menu (and a message) off the screen:
  // at least 100 ms, then until neither shows any more (a slow computer's compositor may need longer), up to 1.5 s.
  // On Wayland the screen can't be read to see: a fixed while, before the desktop is asked.
  double t0 = now_ms();
  for (;;) {
    pump();
    if (!S.shm_busy) present();
    XFlush(S.dpy);
    double waited = now_ms() - t0;
    if (waited >= (S.xwayland ? 150 : 1500)) break;
    if (!S.xwayland && waited >= 100 && !still_shown(M.px, M.ww, M.wh, M.x - M.m, M.y - M.m) && !(toast_was && still_shown(T.px, T.ww, T.wh, T.x, T.y))) break;
    struct timespec ts = { 0, 15000000 };
    nanosleep(&ts, NULL);
  }
  present_now();
  if (S.xwayland) {
    // GNOME's screen recording service gives one frame silently; else the screenshot portal (with its sound)
    int pw = 0, ph = 0;
    uint32_t *pic = mutter_shot(S.win_x, S.win_y, S.W, S.H, &pw, &ph);
    if (!pic) { snip_ask_desktop(0); return; }
    uint32_t *shot = xalloc((size_t)S.W * S.H * 4);
    for (int y = 0; y < S.H; y++) { // at the board's size, if the desktop's scale made it another
      int sy = (int)((y + 0.5) * ph / S.H);
      for (int x = 0; x < S.W; x++) shot[(size_t)y * S.W + x] = pic[(size_t)sy * pw + (int)((x + 0.5) * pw / S.W)];
    }
    free(pic);
    snip_choose(shot);
    return;
  }
  uint32_t *shot = xalloc((size_t)S.W * S.H * 4);
  if (!read_screen(shot, S.win_x, S.win_y, S.W, S.H)) {
    free(shot);
    snip_failed(L("The screen couldn't be read", "Ekran okunamadı"), L("Try again.", "Tekrar deneyin."));
    return;
  }
  snip_choose(shot);
}

// ---- The enlarged snip ----

// One pixel of img (w x h) at (u, v), between its pixels (bilinear); its edge pixels beyond it.
static uint32_t sample(const uint32_t *img, int w, int h, double u, double v) {
  int xa = (int)floor(u), ya = (int)floor(v);
  double fx = u - xa, fy = v - ya;
  int xb = xa + 1, yb = ya + 1;
  xa = xa < 0 ? 0 : xa > w - 1 ? w - 1 : xa; xb = xb < 0 ? 0 : xb > w - 1 ? w - 1 : xb;
  ya = ya < 0 ? 0 : ya > h - 1 ? h - 1 : ya; yb = yb < 0 ? 0 : yb > h - 1 ? h - 1 : yb;
  const uint32_t *ra = img + (size_t)ya * w, *rb = img + (size_t)yb * w;
  uint32_t c = 0xff000000u;
  for (int sh = 0; sh < 24; sh += 8) {
    double top = (ra[xa] >> sh & 255) * (1 - fx) + (ra[xb] >> sh & 255) * fx;
    double bot = (rb[xa] >> sh & 255) * (1 - fx) + (rb[xb] >> sh & 255) * fx;
    c |= (uint32_t)lround(top * (1 - fy) + bot * fy) << sh;
  }
  return c;
}

// The background: the whole screen zoomed in so that the part taken is as large as the board allows (beside the
// menu, keeping its shape, smoothly scaled); round it, the rest of the screen at the same zoom, at half its
// brightness; a border round the part. Without the screen (the desktop's own screenshot tool): dark grey round it.
static void zoom_render(void) {
  free(Z.view);
  Z.view = xalloc((size_t)S.W * S.H * 4);
  // beside the menu, not under it: the side it's on is kept clear
  int m = px(20), left = m, right = m, mx0 = M.x - S.win_x, mx1 = mx0 + BAR_W;
  if (mx1 > 0 && mx0 < S.W) {
    if (mx0 + mx1 < S.W) left = mx1 + m > m ? mx1 + m : m;
    else right = S.W - mx0 + m > m ? S.W - mx0 + m : m;
  }
  if (left + right > S.W / 2) left = right = m; // too narrow a board for that
  double k = fmin((double)(S.W - left - right) / Z.w, (double)(S.H - 2 * m) / Z.h);
  if (k <= 0) k = fmin((double)S.W / Z.w, (double)S.H / Z.h);
  int dw = (int)lround(Z.w * k), dh = (int)lround(Z.h * k), x0 = left + (S.W - left - right - dw) / 2, y0 = (S.H - dh) / 2;
  if (dw < 1) dw = 1;
  if (dh < 1) dh = 1;
  int whole = Z.back && Z.bw == S.W && Z.bh == S.H; // the screen it came from, to fill round it
  const uint32_t *img = whole ? Z.back : Z.src;
  int iw = whole ? Z.bw : Z.w, ih = whole ? Z.bh : Z.h;
  double ox = whole ? Z.sx : 0, oy = whole ? Z.sy : 0; // where the part is in img
  for (int y = 0; y < S.H; y++) {
    double v = oy + (y - y0 + 0.5) / k - 0.5;
    int in_y = y >= y0 && y < y0 + dh;
    uint32_t *out = Z.view + (size_t)y * S.W;
    for (int x = 0; x < S.W; x++) {
      double u = ox + (x - x0 + 0.5) / k - 0.5;
      if (in_y && x >= x0 && x < x0 + dw) out[x] = sample(img, iw, ih, u, v);
      else if (whole && u > -0.5 && v > -0.5 && u < iw - 0.5 && v < ih - 0.5) out[x] = 0xff000000u | scale(sample(img, iw, ih, u, v), 128);
      else out[x] = 0xff202124u;
    }
  }
  // the border: white just outside the picture, then a thin dark line, so it shows on anything
  int bw = px(3) > 2 ? px(3) : 2;
  for (int y = y0 - bw - 1; y < y0 + dh + bw + 1; y++) {
    if (y < 0 || y >= S.H) continue;
    for (int x = x0 - bw - 1; x < x0 + dw + bw + 1; x++) {
      if (x < 0 || x >= S.W || (x >= x0 && x < x0 + dw && y >= y0 && y < y0 + dh)) continue;
      int outer = x < x0 - bw || x >= x0 + dw + bw || y < y0 - bw || y >= y0 + dh + bw;
      uint32_t *o = &Z.view[(size_t)y * S.W + x];
      *o = outer ? 0xff000000u | scale(*o, 150) : 0xffffffffu;
    }
  }
  mark(full_rect());
}

// Every stroke shown now is put away (as clearing does, so Undo could bring it back); their ids, or NULL.
static int *put_away(int *n) {
  int *ids = malloc(sizeof(int) * (S.nstrokes + 1));
  *n = 0;
  for (int i = 0; i < S.nstrokes; i++) if (S.strokes[i].alive) { S.strokes[i].alive = 0; ids[(*n)++] = i; }
  if (!*n) { free(ids); return NULL; }
  push_op(ids, *n, 0);
  return ids;
}

// Shows `pic` (w x h, which it takes) enlarged on the board, on a page of its own: the drawing there is set aside
// until it closes. A new snip while one is shown replaces the picture and starts its page afresh.
static void zoom_open(uint32_t *pic, int w, int h, uint32_t *back, int bx, int by) {
  settle();
  free(Z.src);
  Z.src = pic; Z.w = w; Z.h = h;
  free(Z.back);
  Z.back = back; Z.bw = S.W; Z.bh = S.H; Z.sx = bx; Z.sy = by;
  int n = 0, *ids = put_away(&n);
  if (!Z.view) { // the drawing from before: kept to come back
    if (ids) { Z.aside = malloc(sizeof(int) * n); memcpy(Z.aside, ids, sizeof(int) * n); Z.naside = n; }
  } // else what was drawn on the last picture just goes, as clearing it would
  zoom_render();
  redraw_region(full_rect());
  render_icons();
}

// Closes the enlarged snip: what was drawn on it is cleared (Undo brings it back) and the drawing from before returns.
static void zoom_close(void) {
  if (!Z.view) return;
  settle();
  int n = 0;
  put_away(&n);
  if (Z.naside) {
    for (int i = 0; i < Z.naside; i++) S.strokes[Z.aside[i]].alive = 1;
    push_op(Z.aside, Z.naside, 1); // the op keeps the ids
    Z.aside = NULL; Z.naside = 0;
  }
  free(Z.view); Z.view = NULL;
  free(Z.src); Z.src = NULL;
  free(Z.back); Z.back = NULL;
  redraw_region(full_rect());
  render_icons();
}

// Ends a snip, taken or not: the board goes back to how it was (or away, if drawing was off) and the menu returns.
static void snip_end(void) {
  if (!S.snip.on) return;
  if (S.snip.on >= 4) portal_shot_cancel();
  stop_anim(&S.snip.flash);
  S.snip.on = 0; S.snip.dragging = 0;
  free(S.snip.shot); S.snip.shot = NULL;
  free(S.snip.hint); S.snip.hint = NULL;
  XDefineCursor(S.dpy, S.win, S.tool == ERASER ? S.cur_erase : S.cur_draw);
  uint32_t *pic = S.snip.taken, *back = S.snip.taken_back; S.snip.taken = S.snip.taken_back = NULL;
  if (!pic) { free(back); back = NULL; }
  if (!S.snip.was_drawing && !pic) {
    S.unmap_expected = 1; XUnmapWindow(S.dpy, S.win);
    XSetInputFocus(S.dpy, PointerRoot, RevertToPointerRoot, CurrentTime);
  } else mark(full_rect());
  XMapRaised(S.dpy, M.win); M.dirty = 1;
  if (T.open) XRaiseWindow(S.dpy, T.win);
  if (pic) { // the snip, enlarged, to draw on: drawing turns on for it
    zoom_open(pic, S.snip.taken_w, S.snip.taken_h, back, S.snip.taken_x, S.snip.taken_y);
    if (!S.drawing) set_drawing(1);
  }
}

// The pointer or a finger while snipping (board coordinates): press and drag to choose, let go to take it.
// The right button cancels.
static void snip_input(int begin, int moving, int end, double x, double y, int button, int touch, long id) {
  if (S.snip.on != 1) return;
  if (begin && button == 3) { snip_end(); return; }
  if (begin && !S.snip.dragging && x >= S.snip.cancel_box.x0 && x < S.snip.cancel_box.x1 && y >= S.snip.cancel_box.y0 && y < S.snip.cancel_box.y1) {
    snip_end(); // the hint's Cancel
    return;
  }
  if (begin && button == 1 && !S.snip.dragging) {
    S.snip.dragging = 1; S.snip.touch = touch; S.snip.id = id;
    S.snip.ax = S.snip.bx = x; S.snip.ay = S.snip.by = y;
    mark(S.snip.hint_box); // the hint goes while choosing
    snip_select();
    return;
  }
  if (!S.snip.dragging || touch != S.snip.touch || (touch && id != S.snip.id)) return;
  if (moving) { S.snip.bx = x; S.snip.by = y; snip_select(); }
  else if (end && (touch || button == 1)) { S.snip.bx = x; S.snip.by = y; snip_select(); snip_take(); }
}

// ---- The settings panel (declared with the menu) ----

static void save_settings(void);
static void set_board_opacity(void);
static void set_ui_scale(double s);

static double *slider_value(int key) {
  return key == SL_ERASER ? &S.eraser_r : key == SL_SIZE ? &pens[P.tool].look.size : (key == SL_STAB || key == SL_FOUNTAIN) ? &pens[P.tool].look.stabilizer : &pens[P.tool].look.nibAngle;
}
static int check_on(int key) {
  if (key == CK_FOUNTAIN) return fountain;
  return key == CK_SHARP ? pens[MARKER].look.taperStart > 0 || pens[MARKER].look.taperEnd > 0
       : key == CK_STRING ? S.show_string : key == CK_STRAIGHT ? pens[HIGHLIGHTER].straight : key == CK_FILL ? S.fill : S.erase_hl_only;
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
  if (pen) { sliders[ns++] = SL_SIZE; sliders[ns++] = t == MARKER && fountain ? SL_FOUNTAIN : SL_STAB; if (pens[t].look.nib) sliders[ns++] = SL_NIB; }
  else sliders[ns++] = SL_ERASER;
  for (int i = 0; i < ns; i++) { add_widget(W_SLIDER, sliders[i], 15, y + 29.1, 260, 18); y += 54.4; }
  int checks[4], nc = 0;
  if (t == MARKER) checks[nc++] = CK_FOUNTAIN;
  if (t == MARKER && !fountain) checks[nc++] = CK_SHARP;
  if (pen && !(t == MARKER && fountain)) checks[nc++] = CK_STRING;
  if (t == HIGHLIGHTER) checks[nc++] = CK_STRAIGHT;
  if (pen) checks[nc++] = CK_FILL; // Fill shapes (S), for every pen
  if (!pen) checks[nc++] = CK_ERASE_HL;
  for (int i = 0; i < nc; i++) { P.lines[P.nlines++] = y; add_widget(W_CHECK, checks[i], 15, y + 1, 260, 36.2); y += 37.2; }
  P.lines[P.nlines++] = y; // the menu's size: a label, then the sizes as buttons
  for (int i = 0; i < 4; i++) add_widget(W_SIZE, i, 87 + i * 48, y + 5, 44, 28);
  y += 38;
  y += 6; // .panel-foot
  P.lines[P.nlines++] = -y;
  const char *label = t < ERASER ? L("Reset this pen", "Bu kalemi sıfırla") : L("Reset the eraser", "Silgiyi sıfırla");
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
  static const char *ICONS[] = { "pen", "chisel", "highlighter", "eraser" };
  panel_roundrect(15, 13, 28, 28, 9, BAR_TOOL, 190);
  Rect ic = panel_rect(17, 15, 24, 24);
  icon_stroke(&P.cov, t == MARKER && fountain ? "pen-tool" : ICONS[t], P.m + 21 * (float)UI, P.m + 19 * (float)UI, 16 * (float)UI, 2, ic);
  panel_fill(ic, t < ERASER ? pens[t].color : TEXT, 255);
  panel_text(t == MARKER && fountain ? row_name(R_MARKER) : TOOL_TITLES[t][TR], 52, 13 + (28 - 19.6) / 2, 19.6, 14, 1, 0, TEXT);
  for (int i = 0; i < P.nlines; i++) panel_hline(fabs(P.lines[i]), P.lines[i] < 0 ? 1 : 15, P.lines[i] < 0 ? PANEL_W - 1 : 275);
  for (int i = 0; i < P.n; i++) {
    Widget *w = &P.w[i];
    int hov = i == P.hovered;
    if (w->kind == W_THICK) { // a dot as big as the thickness, compared to the thickest (renderThickness)
      double size = preset(t, w->key), d = lround(4 + 14 * size / preset(t, 2));
      int on = pens[t].look.size == size;
      if (on) {
        panel_roundrect(w->x, w->y, w->w, w->h, 8, INK, SELECTED_A);
        panel_roundrect(w->x, w->y, w->w, w->h, 8, ACCENT, 255); // inset 1.5px ring: the outline, then the inside again
        panel_roundrect(w->x + 1.5, w->y + 1.5, w->w - 3, w->h - 3, 6.5, SURFACE, 255);
        panel_roundrect(w->x + 1.5, w->y + 1.5, w->w - 3, w->h - 3, 6.5, ACCENT, SELECTED_A);
      } else if (hov) panel_roundrect(w->x, w->y, w->w, w->h, 8, INK, PHOVER_A);
      panel_disc(w->x + w->w / 2, w->y + w->h / 2, d / 2, pens[t].hl ? pens[t].color : TEXT, 255);
    } else if (w->kind == W_SLIDER) {
      double v = *slider_value(w->key), shown = w->key == SL_ERASER ? v * 2 : v;
      double f = fmin(1, fmax(0, (v - SLIDER[w->key].min) / (SLIDER[w->key].max - SLIDER[w->key].min)));
      char value[32];
      snprintf(value, sizeof value, "%g%s", shown, SLIDER[w->key].unit);
      panel_text(SLIDER[w->key].label[TR], 15, w->y - 21.9, 18.2, 13, 0, 0, TEXT);
      panel_text(value, 275, w->y - 21.9, 18.2, 13, 0, 1, MUTED);
      double cy = w->y + 9, cx = w->x + 8 + f * (w->w - 16), r = P.dragging == i ? 8 * 1.12 : 8;
      panel_roundrect(w->x, cy - 2, w->w, 4, 2, INK, TRACK_A); // the track, filled up to the value
      if (f > 0) panel_roundrect(w->x, cy - 2, f * w->w, 4, 2, ACCENT, 255);
      panel_disc(cx, cy + 1, r + 0.5, 0, 40); // the thumb: a ring on white, with a soft shadow
      if (hov || P.dragging == i) panel_disc(cx, cy, r + 4, ACCENT, 32);
      panel_disc(cx, cy, r, ACCENT, 255);
      panel_disc(cx, cy, r - 2, SURFACE, 255);
    } else if (w->kind == W_CHECK) { // a label, and a switch on the right
      int on = check_on(w->key);
      panel_text(CHECK_LABEL[w->key][TR], 15, w->y + 9, 18.2, 13, 0, 0, TEXT);
      double sx = 245, sy = w->y + 9.1;
      double progress = fmin(1, fmax(0, !!on + switch_offset[w->key]));
      panel_roundrect(sx, sy, 30, 18, 9, INK, TRACK_A);
      panel_roundrect(sx, sy, 30, 18, 9, ACCENT, (unsigned)lround(255 * progress));
      double kx = sx + 9 + 12 * progress;
      panel_disc(kx, sy + 9 + 1, 7.3, 0, 40);
      panel_disc(kx, sy + 9, 7, SURFACE, 255);
    } else if (w->kind == W_SIZE) {
      if (w->key == 0) panel_text(L("Menu size", "Menü boyutu"), 15, w->y - 4 + 9, 18.2, 13, 0, 0, TEXT);
      int on = lround(UI * 100) == MENU_SIZES[w->key];
      if (on) {
        panel_roundrect(w->x, w->y, w->w, w->h, 8, ACCENT, 255);
        panel_roundrect(w->x + 1.5, w->y + 1.5, w->w - 3, w->h - 3, 6.5, SURFACE, 255);
        panel_roundrect(w->x + 1.5, w->y + 1.5, w->w - 3, w->h - 3, 6.5, ACCENT, SELECTED_A);
      } else if (hov) panel_roundrect(w->x, w->y, w->w, w->h, 8, INK, PHOVER_A);
      char label[8];
      snprintf(label, sizeof label, "%d%%", MENU_SIZES[w->key]);
      panel_text(label, w->x + w->w / 2, w->y + (w->h - 18.2) / 2, 18.2, 13, 0, 2, TEXT);
    } else if (w->kind == W_RESET) {
      if (hov) panel_roundrect(w->x, w->y, w->w, w->h, 8, INK, PHOVER_A);
      panel_text(t < ERASER ? L("Reset this pen", "Bu kalemi sıfırla") : L("Reset the eraser", "Silgiyi sıfırla"), w->x + 8, w->y + 6, 18.2, 13, 0, 0, TEXT);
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
  if (w->kind == W_THICK) pens[t].look.size = preset(t, w->key);
  else if (w->kind == W_SLIDER) { P.dragging = i; set_slider(w, (wx - P.m) / UI); }
  else if (w->kind == W_CHECK) {
    double *offset = &switch_offset[w->key];
    *offset += check_on(w->key) ? 1 : -1;
    animate(offset, 0, 185, 0, EASE_OUT, NULL);
    if (w->key == CK_FOUNTAIN) {
      swap_pen_style();
      render_icons();
      P.hovered = -1;
      panel_build();
      panel_place();
    } else if (w->key == CK_SHARP) { // tapered ends, as the marker has by default (or SHARP_ENDS)
      InkLook *l = &pens[MARKER].look, *d = &pen_defaults[MARKER].look;
      int on = !check_on(CK_SHARP);
      l->taperStart = on ? (d->taperStart ? d->taperStart : SHARP_ENDS) : 0;
      l->taperEnd = on ? (d->taperEnd ? d->taperEnd : SHARP_ENDS) : 0;
      S.reshape |= 1 << MARKER;
    } else if (w->key == CK_STRING) S.show_string = !S.show_string;
    else if (w->key == CK_FILL) S.fill = !S.fill;
    else if (w->key == CK_STRAIGHT) pens[HIGHLIGHTER].straight = !pens[HIGHLIGHTER].straight;
    else S.erase_hl_only = !S.erase_hl_only;
  } else if (w->kind == W_SIZE) { set_ui_scale(MENU_SIZES[w->key] / 100.0); return; }
  else if (w->kind == W_RESET) {
    if (t == ERASER) { S.eraser_r = ERASER_RADIUS; S.erase_hl_only = 0; }
    else if (t == MARKER && fountain) pens[t].look = fountain_default;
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
    if (st->shape || ink_fountain(&st->look) || !(S.reshape >> st->pen & 1)) continue;
    if (st->alive) r = rect_union(r, st->box);
    double size = st->look.size;
    st->look = st->pen == MARKER && fountain ? alternate : pens[st->pen].look;
    st->look.size = size;
    st->box = ink_bounds(st->pts.p, st->pts.n, &st->look);
    if (st->alive) r = rect_union(r, st->box);
  }
  S.reshape = 0;
  S.changes++; S.change_t = now_ms();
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
  M.px = xalloc(n * 4); M.deco = xalloc(n * 4);
  M.cov = (Cover){ xalloc(n), M.ww, M.wh }; M.glyph = (Cover){ xalloc(n), M.ww, M.wh };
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
  free(M.px); free(M.deco); free(M.cov.px); free(M.glyph.px);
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

// The desktop's own scale for big screens (Xft.dpi / 96, which GNOME and XFCE set), as the nearest menu size.
static double desktop_scale(void) {
  const char *rm = XResourceManagerString(S.dpy), *at = rm ? strstr(rm, "Xft.dpi:") : NULL;
  if (!at) return 1;
  double k = strtod(at + 8, NULL) / 96, best = 1;
  for (int i = 0; i < 4; i++) if (fabs(MENU_SIZES[i] / 100.0 - k) < fabs(best - k)) best = MENU_SIZES[i] / 100.0;
  return best;
}

static void setup(void) {
  S.screen = DefaultScreen(S.dpy);
  S.root = RootWindow(S.dpy, S.screen);
  int xw_op, xw_ev, xw_err;
  S.xwayland = XQueryExtension(S.dpy, "XWAYLAND", &xw_op, &xw_ev, &xw_err);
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
  S.a_clipboard = XInternAtom(S.dpy, "CLIPBOARD", False);
  S.a_targets = XInternAtom(S.dpy, "TARGETS", False);
  S.a_png = XInternAtom(S.dpy, "image/png", False);
  S.a_timestamp = XInternAtom(S.dpy, "TIMESTAMP", False);
  S.a_save_targets = XInternAtom(S.dpy, "SAVE_TARGETS", False);
  S.a_clip_manager = XInternAtom(S.dpy, "CLIPBOARD_MANAGER", False);
  a_multiple = XInternAtom(S.dpy, "MULTIPLE", False);
  a_atom_pair = XInternAtom(S.dpy, "ATOM_PAIR", False);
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
  if (!ui_chosen && !S.bench) UI = desktop_scale();
  make_menu_window();
}

static void resize_to(int w, int h) {
  if (w == S.W && h == S.H) return;
  if (S.snip.on) snip_end(); // its picture is the board's old size
  if (S.use_shm) { XShmDetach(S.dpy, &S.shm); XSync(S.dpy, False); shmdt(S.shm.shmaddr); S.img->data = NULL; }
  XDestroyImage(S.img);
  free(S.ink); free(S.hl); free(S.bg); free(S.live.px); free(S.tip.px); free(S.fx.px);
  S.W = w; S.H = h; S.shm_busy = 0;
  S.dirty = (Rect){ 0, 0, 0, 0 }; // it was for the old size
  make_image(); make_buffers();
  grab_backdrop();
  if (Z.view) zoom_render();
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
  arm_close(0);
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
  S.event_time = e->time;
  int on_menu = e->event == M.win, touch = c->evtype >= XI_TouchBegin && c->evtype <= XI_TouchEnd;
  int begin = c->evtype == XI_ButtonPress || c->evtype == XI_TouchBegin;
  int moving = c->evtype == XI_Motion || c->evtype == XI_TouchUpdate;
  int end = c->evtype == XI_ButtonRelease || c->evtype == XI_TouchEnd;
  if (!touch && (e->flags & XIPointerEmulated)) return; // a touch, already seen as one
  int button = touch ? 1 : e->detail;
  long id = touch ? e->detail : e->detail;

  if (S.snip.on) { // choosing a part to snip, on the board wherever the pointer is (nothing else while the picture's taken)
    if (S.snip.on == 1 && e->event != T.win) snip_input(begin, moving, end, e->root_x - S.win_x, e->root_y - S.win_y, button, touch, id);
    if (!(T.win && e->event == T.win)) return;
  }
  if (T.win && e->event == T.win) { // the message: its button, or a click to put it away; hovering keeps it
    if (begin) toast_press(e->event_x, e->event_y);
    else if (moving && T.open) T.until = fmax(T.until, now_ms() + 2500);
    return;
  }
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
  KeySym k = XLookupKeysym(e, 0);
  if (S.snip.on) { // Esc: no snip; Enter: all of the screen
    if ((S.snip.on == 1 || S.snip.on == 4) && k == XK_Escape) snip_end();
    else if (S.snip.on == 1 && (k == XK_Return || k == XK_KP_Enter) && !S.snip.dragging) { S.snip.sel = (Rect){ 0, 0, 0, 0 }; snip_take(); }
    return;
  }
  if (!S.drawing) return; // keys are for the apps then
  int ctrl = e->state & ControlMask, shift = e->state & ShiftMask;
  if ((k == XK_Shift_L || k == XK_Shift_R) && S.g.active && !S.g.erase && !S.g.finishing) straighten();
  else if (k == XK_Escape) { if (panel_is_open()) panel_close(); else if (Z.view) zoom_close(); else set_drawing(0); } // Esc closes the settings, then an enlarged snip, first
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
  if (S.snip.on) { S.snip.was_drawing = 0; snip_end(); }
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
    else if (T.win && ev->xexpose.window == T.win) toast_paint();
    else mark((Rect){ ev->xexpose.x, ev->xexpose.y, ev->xexpose.x + ev->xexpose.width, ev->xexpose.y + ev->xexpose.height });
  } else if (ev->type == VisibilityNotify && (ev->xvisibility.window == M.win || (P.win && ev->xvisibility.window == P.win) || (T.win && ev->xvisibility.window == T.win))) {
    if (ev->xvisibility.state != VisibilityUnobscured) XRaiseWindow(S.dpy, ev->xvisibility.window); // keep the menu and panel on top
  } else if (ev->type == KeyPress) {
    handle_key(&ev->xkey);
  } else if (ev->type == MapNotify && ev->xmap.window == S.win) {
    S.mapped = 1; S.unmap_expected = 0;
    XRaiseWindow(S.dpy, M.win);
    if (T.open) XRaiseWindow(S.dpy, T.win);
    board_moved();
    if (S.drawing || S.snip.on) XSetInputFocus(S.dpy, S.win, RevertToParent, CurrentTime);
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
  } else if (ev->type == SelectionRequest) {
    clipboard_request(&ev->xselectionrequest);
  } else if (ev->type == SelectionClear) {
    if (ev->xselectionclear.selection == S.a_clipboard) { free(S.clip.data); S.clip.data = NULL; S.clip.n = 0; } // something else was copied
    else if (ev->xselectionclear.selection == S.a_owner) S.running = 0; // another copy took over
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
    else if (a->v == &T.shown) toast_opacity();
    else if (a->v == &S.snip.flash) mark(S.snip.sel);
    else if (a->v == &M.tap) mark_menu_row(M.tapped);
    else {
      int key = 0, r = 0;
      while (key < CK_COUNT && a->v != &switch_offset[key]) key++;
      while (r < NROWS && a->v != &M.hover[r]) r++;
      if (key < CK_COUNT) P.dirty = 1;
      else if (r < NROWS) mark_menu_row(r);
      else M.dirty = 1;
    }
    if (p >= 1) { a->on = 0; if (a->done) a->done(); }
  }
  if (M.gliding) glide_step(now);
  if (T.open && now >= T.until) toast_hide();
  if (S.close_armed && now >= S.close_armed) arm_close(0);
  if (B.row >= 0 && !B.shown && !S.close_armed && now >= B.due && M.hovered == B.row && !M.dragging && !S.g.active && !S.snip.on)
    tip_show(B.row, row_name(B.row), 0);
}

// ---- The main loop ----

static void pump(void);

static void save_drawing(void);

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
  if (S.snip.on >= 4) snip_desktop_answer();
  if (S.changes != S.saved_changes && !S.g.active && t - S.change_t >= 1500) save_drawing();
  paint_menu();
  if (P.open && P.dirty) panel_paint();
  if (!S.shm_busy) present();
  XFlush(S.dpy);
  int busy = S.snip.on >= 4 || animating() || M.gliding || S.g.active || T.open || S.close_armed || (B.row >= 0 && !B.shown) || S.changes != S.saved_changes;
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
  for (double until = now_ms() + SNAP_HOLD_MS + 150; now_ms() < until;) {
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
  printf("%-12s %-9s %s, recognised in %.2f ms; holding still drew %ld frames\n", what, shape_name(name),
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
      M.fold = k / 4.0; M.rows_a = 1 - fmin(1, k / 3.0); M.dirty = 1; paint_menu();
      snprintf(path, sizeof path, "%s-menu-%d.ppm", dump, k);
      dump_ppm(path, M.px, M.ww, M.wh, M.ww);
    }
    M.fold = 0; M.rows_a = 1; M.dirty = 1;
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

// ---- Keeping the drawing ----
//
// What's drawn is saved (~/.config/mathboard-overlay/drawing) a moment after each change and on closing, so a
// crash or a close doesn't lose it. The next start opens clear, as the Electron overlay does, and Undo brings it
// back: it's loaded as a clear that can be undone.
#define SAVED_DRAWING "drawing"
static const char DRAWING_MAGIC[4] = { 'M', 'B', 'D', '1' };

static void save_drawing(void) {
  if (S.bench) return;
  char path[600], tmp[620];
  config_path(path, sizeof path, SAVED_DRAWING);
  uint32_t alive = 0;
  for (int i = 0; i < S.nstrokes; i++) alive += S.strokes[i].alive;
  S.saved_changes = S.changes;
  if (!alive) { remove(path); return; }
  snprintf(tmp, sizeof tmp, "%s.new", path);
  FILE *f = fopen(tmp, "wb");
  if (!f) return;
  fwrite(DRAWING_MAGIC, 1, 4, f);
  fwrite(&alive, 4, 1, f);
  for (int i = 0; i < S.nstrokes; i++) {
    const Stroke *st = &S.strokes[i];
    if (!st->alive) continue;
    uint8_t head[4] = { st->shape ? 1 : 0, (uint8_t)st->pen, (uint8_t)st->hl, (uint8_t)st->fill };
    uint32_t color = st->color, n = (uint32_t)st->pts.n;
    fwrite(head, 1, 4, f); fwrite(&color, 4, 1, f); fwrite(&st->look, sizeof st->look, 1, f);
    if (st->shape) fwrite(st->shape, sizeof *st->shape, 1, f);
    else { fwrite(&n, 4, 1, f); fwrite(st->pts.p, sizeof(InkPt), n, f); }
  }
  int ok = !ferror(f);
  if (fclose(f) || !ok) remove(tmp);
  else rename(tmp, path); // whole or not at all
}

static int finite_look(const InkLook *l) {
  const double v[] = { l->size, l->stabilizer, l->smoothing, l->cornerAngle, l->thinning, l->taperStart, l->taperEnd, l->nibAngle, l->nibEdge };
  for (size_t i = 0; i < sizeof v / sizeof v[0]; i++) if (!isfinite(v[i]) || fabs(v[i]) > 1e4) return 0;
  return (!ink_fountain(l) || l->nibEdge <= 1) && l->size > 0 && l->size <= 400 && (l->nib == 0 || l->nib == 1);
}

// Loads the last drawing as cleared (Undo brings it back). Anything malformed ends the reading there.
static void load_drawing(void) {
  if (S.bench) return;
  char path[600];
  config_path(path, sizeof path, SAVED_DRAWING);
  uint8_t *d;
  size_t len, at = 8;
  if (!read_file(path, &d, &len)) return;
  uint32_t count = 0;
  if (len >= 8 && !memcmp(d, DRAWING_MAGIC, 4)) memcpy(&count, d + 4, 4);
  int *ids = malloc(sizeof(int) * (count ? count : 1)), n = 0;
  for (uint32_t k = 0; k < count && ids; k++) {
    if (len - at < 8 + sizeof(InkLook)) break;
    uint8_t head[4];
    uint32_t color;
    InkLook look;
    memcpy(head, d + at, 4); memcpy(&color, d + at + 4, 4); memcpy(&look, d + at + 8, sizeof look);
    at += 8 + sizeof look;
    if (head[0] > 1 || head[1] > 2 || head[2] > 1 || head[3] > 1 || !finite_look(&look)) break;
    Pen pen = pens[head[1]];
    pen.look = look; pen.color = color & 0xffffff; pen.hl = head[2];
    if (head[0]) { // a shape
      if (len - at < sizeof(Shape)) break;
      Shape sh;
      memcpy(&sh, d + at, sizeof sh);
      at += sizeof sh;
      int ok = sh.name > SHAPE_NONE && sh.name <= SHAPE_POLYGON && sh.npaths >= 1 && sh.npaths <= 2;
      for (int p = 0; ok && p < sh.npaths; p++) {
        ok = sh.path[p].n >= 1 && sh.path[p].n <= SHAPE_MAX_PTS;
        for (int q = 0; ok && q < sh.path[p].n; q++) ok = isfinite(sh.path[p].p[q].x) && isfinite(sh.path[p].p[q].y);
      }
      if (!ok) break;
      int fill = S.fill;
      S.fill = head[3]; // add_shape takes Fill shapes as it is
      ids[n] = add_shape(&sh, &pen);
      S.fill = fill;
    } else {
      uint32_t np;
      if (len - at < 4) break;
      memcpy(&np, d + at, 4);
      at += 4;
      if (!np || np > (len - at) / sizeof(InkPt)) break;
      InkPts pts = { malloc(sizeof(InkPt) * np), (int)np, (int)np };
      if (!pts.p) break;
      memcpy(pts.p, d + at, sizeof(InkPt) * np);
      at += sizeof(InkPt) * np;
      int ok = 1;
      for (uint32_t q = 0; ok && q < np; q++) ok = isfinite(pts.p[q].x) && isfinite(pts.p[q].y) && isfinite(pts.p[q].v);
      if (!ok) { pts_free(&pts); break; }
      ids[n] = add_stroke(pts, &pen);
    }
    S.strokes[ids[n]].pen = head[1]; // (add_stroke reads it from where `pen` is, a copy here)
    S.strokes[ids[n]].alive = 0;
    n++;
  }
  free(d);
  if (n) { push_op(ids, n, 0); render_icons(); } // cleared: Undo brings it back
  else free(ids);
  S.saved_changes = S.changes; // nothing new to save yet
}

// ---- An apps-menu entry ----
//
// Teachers start it from a USB stick, and next time it should be in the apps menu. So when it starts, it keeps a
// copy of itself and its icon in ~/.local/share/mathboard-overlay (replacing an older copy) and lists that copy in
// the apps menu as "Mathboard Overlay" (~/.local/share/applications), even once the stick is gone. No admin rights.
#include "app-icon.h"

static int read_file(const char *path, uint8_t **data, size_t *n) {
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  size_t cap = 1 << 16, len = 0;
  uint8_t *buf = malloc(cap);
  for (size_t got; buf && (got = fread(buf + len, 1, cap - len, f)) > 0;) {
    len += got;
    if (len == cap) { uint8_t *more = realloc(buf, cap *= 2); if (!more) { free(buf); buf = NULL; } else buf = more; }
  }
  int ok = buf && !ferror(f);
  fclose(f);
  if (!ok) { free(buf); return 0; }
  *data = buf; *n = len;
  return 1;
}

// Writes `data` to `path` unless it already holds it, through a temporary file so it's whole or not at all.
static void write_if_changed(const char *path, const void *data, size_t n, mode_t mode) {
  uint8_t *old;
  size_t on;
  if (read_file(path, &old, &on)) { int same = on == n && !memcmp(old, data, n); free(old); if (same) return; }
  char tmp[1100];
  snprintf(tmp, sizeof tmp, "%s.new", path);
  int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, mode);
  if (fd < 0) return;
  int ok = 1;
  for (size_t at = 0; ok && at < n;) { ssize_t k = write(fd, (const uint8_t *)data + at, n - at); if (k <= 0) ok = 0; else at += (size_t)k; }
  ok = ok && fchmod(fd, mode) == 0;
  if (close(fd) || !ok || rename(tmp, path)) unlink(tmp);
}

static void install_menu_entry(void) {
  const char *home = getenv("HOME"), *xdg = getenv("XDG_DATA_HOME");
  if (S.bench || getenv("MATHBOARD_NO_INSTALL") || !home) return;
  char share[600], dir[700], exe[800], self[1024], icon[800], apps[700], entry_path[800], entry[4096];
  if (xdg && *xdg) snprintf(share, sizeof share, "%s", xdg);
  else { snprintf(share, sizeof share, "%s/.local", home); mkdir(share, 0755); snprintf(share, sizeof share, "%s/.local/share", home); }
  mkdir(share, 0755);
  snprintf(dir, sizeof dir, "%s/mathboard-overlay", share);
  mkdir(dir, 0755);
  snprintf(exe, sizeof exe, "%s/mathboard-overlay", dir);
  ssize_t k = readlink("/proc/self/exe", self, sizeof self - 1);
  if (k <= 0) return;
  self[k] = 0;
  if (strcmp(self, exe)) { // running from somewhere else (a USB stick, a download): keep this copy
    uint8_t *bin;
    size_t n;
    if (read_file("/proc/self/exe", &bin, &n)) { write_if_changed(exe, bin, n, 0755); free(bin); }
  }
  if (access(exe, X_OK) || strpbrk(exe, "\"`$\\")) return; // no copy (or a path the menu can't run)
  snprintf(icon, sizeof icon, "%s/icon.svg", dir);
  write_if_changed(icon, APP_ICON_SVG, sizeof APP_ICON_SVG - 1, 0644);
  snprintf(apps, sizeof apps, "%s/applications", share);
  mkdir(apps, 0755);
  snprintf(entry_path, sizeof entry_path, "%s/mathboard-overlay.desktop", apps);
  snprintf(entry, sizeof entry,
           "[Desktop Entry]\nType=Application\nName=Mathboard Overlay\n"
           "GenericName=Draw on the screen\nGenericName[tr]=Ekrana çizim\n"
           "Comment=Draw over anything on the screen, and snip parts of it\n"
           "Comment[tr]=Ekrandaki her şeyin üzerine çizin, parçalarını kopyalayın\n"
           "Exec=\"%s\"\nIcon=%s\nTerminal=false\nStartupNotify=false\nCategories=Education;\n"
           "Keywords=draw;pen;marker;whiteboard;board;annotate;snip;screenshot;çiz;kalem;tahta;ekran;\n"
           "Actions=toggle;\n\n[Desktop Action toggle]\nName=Turn drawing on or off\nName[tr]=Çizimi aç ya da kapat\nExec=\"%s\" --toggle\n",
           exe, icon, exe);
  write_if_changed(entry_path, entry, strlen(entry), 0644);
}

// ---- Main ----

static volatile sig_atomic_t stop_requested;
static void on_signal(int sig) { (void)sig; stop_requested = 1; }

int main(int argc, char **argv) {
  reduced_motion = getenv("MATHBOARD_REDUCED_MOTION") != NULL;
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
  pick_language();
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
  load_drawing();
  install_menu_entry();
  if (first_run) { // the two things nobody guesses: the screen is for drawing now, and how to get the apps back
    toast_show(2, L("Draw anywhere on the screen", "Ekranın her yerine çizebilirsiniz"),
               L("To use your apps again, tap the arrow in the menu. Pick a pen to draw again.",
                 "Uygulamalarınızı kullanmak için menüdeki oka dokunun. Yeniden çizmek için bir kalem seçin."), NULL);
    save_settings(); // once
  }

  struct sigaction sa = { 0 };
  sa.sa_handler = on_signal; // no SA_RESTART: poll returns, and the loop ends tidily
  sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL); sigaction(SIGHUP, &sa, NULL);
  S.fps_t0 = now_ms();
  while (S.running && !stop_requested) loop_once();
  settle();
  zoom_close(); // the drawing it set aside is the one kept
  if (S.changes != S.saved_changes) save_drawing();
  write_diagnostics();
  clipboard_handoff(); // a snip can still be pasted after closing
  XCloseDisplay(S.dpy);
  return 0;
}
