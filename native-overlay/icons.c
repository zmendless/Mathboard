// A small SVG reader for Mathboard's icons: <path d="..."> (M L H V C S Q T A Z, absolute and relative) and
// <circle>. Curves and arcs are flattened to short straight pieces; each piece is drawn as a capsule, so the
// strokes get round caps and joins, as Lucide's stroke-linecap/linejoin="round" asks.
#include "icons.h"
#include "icon-data.h"
#include <math.h>
#include <string.h>

#define CURVE_STEPS 12 // pieces per Bézier curve
#define ARC_STEP (M_PI / 16) // largest angle per piece of an arc

typedef struct {
  void (*out)(void *, double, double, double, double); void *ctx;
  double x, y, sx, sy; // current point; start of the subpath
} Path;

static void line_to(Path *p, double x, double y) { p->out(p->ctx, p->x, p->y, x, y); p->x = x; p->y = y; }

static const char *skip(const char *s) { while (*s == ' ' || *s == ',' || *s == '\n' || *s == '\t' || *s == '\r') s++; return s; }
static int digit(char c) { return c >= '0' && c <= '9'; }

// One number. SVG packs them tightly: "0-3.986" is 0 and -3.986, ".5.5" is .5 and .5.
static int number(const char **sp, double *v) {
  const char *s = skip(*sp);
  double sign = 1, n = 0, scale = 1;
  int any = 0;
  if (*s == '+' || *s == '-') { if (*s == '-') sign = -1; s++; }
  while (digit(*s)) { n = n * 10 + (*s++ - '0'); any = 1; }
  if (*s == '.') { s++; while (digit(*s)) { scale /= 10; n += (*s++ - '0') * scale; any = 1; } }
  if (!any) return 0;
  if ((*s == 'e' || *s == 'E') && (digit(s[1]) || ((s[1] == '-' || s[1] == '+') && digit(s[2])))) {
    s++;
    int es = 1, e = 0;
    if (*s == '-' || *s == '+') { if (*s == '-') es = -1; s++; }
    while (digit(*s)) e = e * 10 + (*s++ - '0');
    n *= pow(10, es * e);
  }
  *v = sign * n;
  *sp = s;
  return 1;
}
// An arc's flag is one character, often packed with what follows ("a4 4 0 00-2.756").
static int flag(const char **sp, int *f) {
  const char *s = skip(*sp);
  if (*s != '0' && *s != '1') return 0;
  *f = *s - '0';
  *sp = s + 1;
  return 1;
}
static int numbers(const char **sp, double *v, int n) {
  const char *s = *sp;
  for (int i = 0; i < n; i++) if (!number(&s, &v[i])) return 0;
  *sp = s;
  return 1;
}

static void cubic(Path *p, double x1, double y1, double x2, double y2, double x, double y) {
  double x0 = p->x, y0 = p->y;
  for (int i = 1; i <= CURVE_STEPS; i++) {
    double t = (double)i / CURVE_STEPS, u = 1 - t;
    line_to(p, u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x,
            u * u * u * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y);
  }
}
static void quad(Path *p, double x1, double y1, double x, double y) {
  double x0 = p->x, y0 = p->y;
  for (int i = 1; i <= CURVE_STEPS; i++) {
    double t = (double)i / CURVE_STEPS, u = 1 - t;
    line_to(p, u * u * x0 + 2 * u * t * x1 + t * t * x, u * u * y0 + 2 * u * t * y1 + t * t * y);
  }
}

// An elliptical arc to (x, y), by the SVG spec's endpoint-to-centre conversion (F.6.5), with radii too small to
// reach scaled up (F.6.6).
static void arc(Path *p, double rx, double ry, double rot, int large, int sweep, double x, double y) {
  double x1 = p->x, y1 = p->y;
  if (x1 == x && y1 == y) return;
  rx = fabs(rx); ry = fabs(ry);
  if (rx == 0 || ry == 0) { line_to(p, x, y); return; }
  double phi = rot * M_PI / 180, cs = cos(phi), sn = sin(phi);
  double dx = (x1 - x) / 2, dy = (y1 - y) / 2, xp = cs * dx + sn * dy, yp = -sn * dx + cs * dy;
  double lam = xp * xp / (rx * rx) + yp * yp / (ry * ry);
  if (lam > 1) { rx *= sqrt(lam); ry *= sqrt(lam); }
  double num = rx * rx * ry * ry - rx * rx * yp * yp - ry * ry * xp * xp, den = rx * rx * yp * yp + ry * ry * xp * xp;
  double k = den > 0 ? sqrt(fmax(0, num / den)) : 0;
  if (large == sweep) k = -k;
  double cxp = k * rx * yp / ry, cyp = -k * ry * xp / rx;
  double cx = cs * cxp - sn * cyp + (x1 + x) / 2, cy = sn * cxp + cs * cyp + (y1 + y) / 2;
  double t1 = atan2((yp - cyp) / ry, (xp - cxp) / rx), t2 = atan2((-yp - cyp) / ry, (-xp - cxp) / rx), dt = t2 - t1;
  if (sweep && dt < 0) dt += 2 * M_PI;
  if (!sweep && dt > 0) dt -= 2 * M_PI;
  int n = (int)ceil(fabs(dt) / ARC_STEP);
  if (n < 2) n = 2;
  for (int i = 1; i < n; i++) {
    double t = t1 + dt * i / n, ex = rx * cos(t), ey = ry * sin(t);
    line_to(p, cx + cs * ex - sn * ey, cy + sn * ex + cs * ey);
  }
  line_to(p, x, y); // exactly the end point
}

static void read_path(Path *p, const char *s) {
  char cmd = 0;
  double cx2 = 0, cy2 = 0; // the last control point, for S and T
  char last = 0;
  p->x = p->y = p->sx = p->sy = 0;
  for (;;) {
    s = skip(s);
    if (!*s || *s == '"') return;
    if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z')) cmd = *s++;
    else if (!cmd) return;
    int rel = cmd >= 'a';
    char c = rel ? (char)(cmd - 32) : cmd;
    double ox = rel ? p->x : 0, oy = rel ? p->y : 0, a[6];
    int f1, f2;
    switch (c) {
    case 'Z':
      line_to(p, p->sx, p->sy);
      cmd = 0;
      break;
    case 'M':
      if (!numbers(&s, a, 2)) return;
      p->x = p->sx = a[0] + ox; p->y = p->sy = a[1] + oy;
      cmd = rel ? 'l' : 'L'; // more pairs after a move are lines
      break;
    case 'L': if (!numbers(&s, a, 2)) return; line_to(p, a[0] + ox, a[1] + oy); break;
    case 'H': if (!numbers(&s, a, 1)) return; line_to(p, a[0] + ox, p->y); break;
    case 'V': if (!numbers(&s, a, 1)) return; line_to(p, p->x, a[0] + oy); break;
    case 'C':
      if (!numbers(&s, a, 6)) return;
      cubic(p, a[0] + ox, a[1] + oy, a[2] + ox, a[3] + oy, a[4] + ox, a[5] + oy);
      cx2 = a[2] + ox; cy2 = a[3] + oy;
      break;
    case 'S': {
      if (!numbers(&s, a, 4)) return;
      double x1 = last == 'C' || last == 'S' ? 2 * p->x - cx2 : p->x, y1 = last == 'C' || last == 'S' ? 2 * p->y - cy2 : p->y;
      cubic(p, x1, y1, a[0] + ox, a[1] + oy, a[2] + ox, a[3] + oy);
      cx2 = a[0] + ox; cy2 = a[1] + oy;
      break;
    }
    case 'Q':
      if (!numbers(&s, a, 4)) return;
      quad(p, a[0] + ox, a[1] + oy, a[2] + ox, a[3] + oy);
      cx2 = a[0] + ox; cy2 = a[1] + oy;
      break;
    case 'T': {
      if (!numbers(&s, a, 2)) return;
      double x1 = last == 'Q' || last == 'T' ? 2 * p->x - cx2 : p->x, y1 = last == 'Q' || last == 'T' ? 2 * p->y - cy2 : p->y;
      quad(p, x1, y1, a[0] + ox, a[1] + oy);
      cx2 = x1; cy2 = y1;
      break;
    }
    case 'A':
      if (!numbers(&s, a, 3) || !flag(&s, &f1) || !flag(&s, &f2) || !numbers(&s, a + 3, 2)) return;
      arc(p, a[0], a[1], a[2], f1, f2, a[3] + ox, a[4] + oy);
      break;
    default:
      return;
    }
    last = c;
  }
}

// The number in attribute `name="..."` of the element starting at `el`.
static double attr(const char *el, const char *end, const char *name) {
  char key[16];
  size_t n = strlen(name);
  if (n + 3 > sizeof key) return 0;
  memcpy(key, " ", 1); memcpy(key + 1, name, n); memcpy(key + 1 + n, "=\"", 3);
  const char *at = strstr(el, key);
  double v = 0;
  if (at && at < end) { at += strlen(key); number(&at, &v); }
  return v;
}

// The overlay's own icons, which Mathboard's page doesn't have (Lucide, as in icon-data.h).
static const struct { const char *name, *svg; } OVERLAY_SVG[] = {
  { "chisel", "<path d=\"M3 21 L5 13 L16 2 L22 8 L11 19 Z M5 13 L11 19 M4 18 L7 20\" />" },
  { "scissors", "<circle cx=\"6\" cy=\"6\" r=\"3\" /> <path d=\"M8.12 8.12 12 12\" /> <path d=\"M20 4 8.12 15.88\" /> <circle cx=\"6\" cy=\"18\" r=\"3\" /> <path d=\"M14.8 14.8 20 20\" />" },
  { "check", "<path d=\"M20 6 9 17l-5-5\" />" },
};

int icon_segments(const char *name, void (*out)(void *, double, double, double, double), void *ctx) {
  const char *svg = NULL;
  for (size_t i = 0; i < sizeof ICON_SVG / sizeof ICON_SVG[0]; i++) if (!strcmp(ICON_SVG[i].name, name)) svg = ICON_SVG[i].svg;
  for (size_t i = 0; i < sizeof OVERLAY_SVG / sizeof OVERLAY_SVG[0]; i++) if (!strcmp(OVERLAY_SVG[i].name, name)) svg = OVERLAY_SVG[i].svg;
  if (!svg) return 0;
  Path p = { out, ctx, 0, 0, 0, 0 };
  for (const char *el = strchr(svg, '<'); el; el = strchr(el + 1, '<')) {
    const char *end = strchr(el, '>');
    if (!end) break;
    if (!strncmp(el, "<path", 5)) {
      const char *d = strstr(el, " d=\"");
      if (d && d < end) read_path(&p, d + 4);
    } else if (!strncmp(el, "<circle", 7)) {
      double cx = attr(el, end, "cx"), cy = attr(el, end, "cy"), r = attr(el, end, "r");
      int n = (int)ceil(2 * M_PI / ARC_STEP);
      p.x = cx + r; p.y = cy;
      for (int i = 1; i <= n; i++) line_to(&p, cx + r * cos(2 * M_PI * i / n), cy + r * sin(2 * M_PI * i / n));
    }
  }
  return 1;
}

typedef struct { Cover *m; Rect clip; float x, y, k, r; } Stroker;
static void stroke_piece(void *ctx, double x0, double y0, double x1, double y1) {
  Stroker *s = ctx;
  mask_capsule(s->m, s->x + s->k * (float)x0, s->y + s->k * (float)y0, s->r, s->x + s->k * (float)x1, s->y + s->k * (float)y1, s->r, s->clip);
}

int icon_stroke(Cover *m, const char *name, float x, float y, float size, float stroke, Rect clip) {
  float k = size / 24;
  Stroker s = { m, clip, x, y, k, stroke * k / 2 };
  return icon_segments(name, stroke_piece, &s);
}
