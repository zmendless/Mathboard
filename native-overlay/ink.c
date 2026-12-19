// A line-by-line port of ink.js, so strokes look the same as in Mathboard. Comments there apply here.
#include "ink.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SPACING 1.5
#define CORNER_SPAN 9
#define REFIT_EVERY 6
#define FREEZE_LAG_PER_PX 3
#define MIN_FREEZE_LAG 20
#define FAR_LAG_PER_PX 12
#define MAX_FREEZE_LAG 100
#define LOOKAHEAD_TURN 1
#define SPEED_FOR_MAX_THIN 2
#define MIN_RADIUS 0.35
#define SETTLE_MARGIN 30
#define SETTLE_MS 20 // and, for the fountain pen's smoothing, this much time
#define NIB_HAIRLINE 0.08
#define PRE_SIGMA 2.25
#define K 6          // Math.round(CORNER_SPAN / SPACING)
#define PRE_RADIUS 4 // Math.ceil((2.5 * PRE_SIGMA) / SPACING)
#define BIG 0x3fffffff

typedef struct { double x, y; } V;
typedef struct { V p0, p1, p2, p3; int first, last; } Curve;
typedef struct { Curve *c; int n, cap; } Curves;

static double pre_w[PRE_RADIUS + 1];
static void init_weights(void) {
  static int done = 0;
  if (done) return;
  for (int j = 0; j <= PRE_RADIUS; j++) pre_w[j] = exp(-((j * SPACING) * (j * SPACING)) / (2 * PRE_SIGMA * PRE_SIGMA));
  done = 1;
}

static V sub(V a, V b) { return (V){ a.x - b.x, a.y - b.y }; }
static V add(V a, V b) { return (V){ a.x + b.x, a.y + b.y }; }
static V mul(V a, double s) { return (V){ a.x * s, a.y * s }; }
static double dot(V a, V b) { return a.x * b.x + a.y * b.y; }
static V vp(InkPt p) { return (V){ p.x, p.y }; }
static double distv(V a, V b) { return hypot(a.x - b.x, a.y - b.y); }
static double distp(InkPt a, InkPt b) { return hypot(a.x - b.x, a.y - b.y); }
static int norm(V a, V *out) {
  double l = hypot(a.x, a.y);
  if (l > 1e-9) { *out = (V){ a.x / l, a.y / l }; return 1; }
  return 0;
}
static V norm_or(V a, V fallback) { V r; return norm(a, &r) ? r : fallback; }

void pts_push(InkPts *v, InkPt p) {
  if (v->n == v->cap) { v->cap = v->cap ? v->cap * 2 : 64; v->p = realloc(v->p, sizeof(InkPt) * v->cap); }
  v->p[v->n++] = p;
}
void pts_free(InkPts *v) { free(v->p); *v = (InkPts){ 0 }; }

static void curves_push(Curves *v, Curve c) {
  if (v->n == v->cap) { v->cap = v->cap ? v->cap * 2 : 16; v->c = realloc(v->c, sizeof(Curve) * v->cap); }
  v->c[v->n++] = c;
}

static V bez(const Curve *c, double t) {
  double u = 1 - t, a = u * u * u, b = 3 * u * u * t, d = 3 * u * t * t, e = t * t * t;
  return (V){ a * c->p0.x + b * c->p1.x + d * c->p2.x + e * c->p3.x, a * c->p0.y + b * c->p1.y + d * c->p2.y + e * c->p3.y };
}
static V bezD1(const Curve *c, double t) {
  double u = 1 - t;
  return (V){ 3 * (u * u * (c->p1.x - c->p0.x) + 2 * u * t * (c->p2.x - c->p1.x) + t * t * (c->p3.x - c->p2.x)),
              3 * (u * u * (c->p1.y - c->p0.y) + 2 * u * t * (c->p2.y - c->p1.y) + t * t * (c->p3.y - c->p2.y)) };
}
static V bezD2(const Curve *c, double t) {
  double u = 1 - t;
  return (V){ 6 * (u * (c->p2.x - 2 * c->p1.x + c->p0.x) + t * (c->p3.x - 2 * c->p2.x + c->p1.x)),
              6 * (u * (c->p2.y - 2 * c->p1.y + c->p0.y) + t * (c->p3.y - 2 * c->p2.y + c->p1.y)) };
}

static double *chord_params(const InkPt *P, int first, int last) {
  int n = last - first + 1;
  double *u = malloc(sizeof(double) * n);
  u[0] = 0;
  for (int i = first + 1; i <= last; i++) u[i - first] = u[i - first - 1] + distp(P[i], P[i - 1]);
  double total = u[n - 1] ? u[n - 1] : 1;
  for (int i = 0; i < n; i++) u[i] /= total;
  return u;
}

static Curve generate_bezier(const InkPt *P, int first, int last, const double *u, V tan1, V tan2) {
  V pt1 = vp(P[first]), pt2 = vp(P[last]);
  double c00 = 0, c01 = 0, c11 = 0, x0 = 0, x1 = 0;
  for (int i = 0; i <= last - first; i++) {
    double t = u[i], t1 = 1 - t, b = 3 * t * t1;
    double b0 = t1 * t1 * t1, b1 = b * t1, b2 = b * t, b3 = t * t * t;
    V a1 = mul(tan1, b1), a2 = mul(tan2, b2), p = vp(P[first + i]);
    V tmp = { p.x - pt1.x * (b0 + b1) - pt2.x * (b2 + b3), p.y - pt1.y * (b0 + b1) - pt2.y * (b2 + b3) };
    c00 += dot(a1, a1); c01 += dot(a1, a2); c11 += dot(a2, a2);
    x0 += dot(a1, tmp); x1 += dot(a2, tmp);
  }
  double det = c00 * c11 - c01 * c01, alpha1, alpha2;
  if (fabs(det) > 1e-12) {
    alpha1 = (x0 * c11 - x1 * c01) / det;
    alpha2 = (c00 * x1 - c01 * x0) / det;
  } else {
    double c0 = c00 + c01, c1 = c01 + c11;
    alpha1 = alpha2 = fabs(c0) > 1e-12 ? x0 / c0 : fabs(c1) > 1e-12 ? x1 / c1 : 0;
  }
  double segLength = distv(pt1, pt2), eps = 1e-6 * segLength;
  V line = sub(pt2, pt1);
  if (alpha1 < eps || alpha2 < eps || dot(mul(tan1, alpha1), line) - dot(mul(tan2, alpha2), line) > segLength * segLength)
    alpha1 = alpha2 = segLength / 3;
  return (Curve){ pt1, add(pt1, mul(tan1, alpha1)), add(pt2, mul(tan2, alpha2)), pt2, 0, 0 };
}

static int reparameterize(const InkPt *P, int first, int last, double *u, const Curve *c) {
  for (int i = 0; i <= last - first; i++) {
    V p = vp(P[first + i]);
    double t = u[i];
    V q = sub(bez(c, t), p), d1 = bezD1(c, t), d2 = bezD2(c, t);
    double den = dot(d1, d1) + dot(q, d2);
    if (fabs(den) < 1e-12) u[i] = t;
    else { double v = t - dot(q, d1) / den; u[i] = v < 0 ? 0 : v > 1 ? 1 : v; }
  }
  for (int i = 1; i <= last - first; i++) if (u[i] < u[i - 1]) return 0;
  return 1;
}

static double max_error(const InkPt *P, int first, int last, const Curve *c, const double *u, int *index) {
  double max = -1;
  *index = (first + last) / 2;
  for (int i = first + 1; i < last; i++) {
    V p = bez(c, u[i - first]);
    double d = (p.x - P[i].x) * (p.x - P[i].x) + (p.y - P[i].y) * (p.y - P[i].y);
    if (d >= max) { max = d; *index = i; }
  }
  return max;
}

static void fit_cubic(const InkPt *P, int first, int last, V tan1, V tan2, double err2, Curves *out) {
  if (last - first == 1) {
    V a = vp(P[first]), b = vp(P[last]);
    double d = distv(a, b) / 3;
    curves_push(out, (Curve){ a, add(a, mul(tan1, d)), add(b, mul(tan2, d)), b, first, last });
    return;
  }
  double *u = chord_params(P, first, last);
  double tolerance = err2 * 4;
  int split = 0;
  for (int iter = 0; iter <= 4; iter++) {
    Curve c = generate_bezier(P, first, last, u, tan1, tan2);
    int index;
    double error = max_error(P, first, last, &c, u, &index);
    if (error < err2) { c.first = first; c.last = last; curves_push(out, c); free(u); return; }
    split = index;
    if (error >= tolerance || !reparameterize(P, first, last, u, &c)) break;
    tolerance = error;
  }
  free(u);
  V center = norm_or(sub(vp(P[split - 1]), vp(P[split + 1])), tan2);
  fit_cubic(P, first, split, tan1, center, err2, out);
  fit_cubic(P, split, last, mul(center, -1), tan2, err2, out);
}

static V end_tangent(const InkPt *P, int from, int to) {
  int step = to > from ? 1 : -1, span = abs(to - from);
  int m = from + step * (span < 4 ? span : 4);
  return norm_or(sub(vp(P[m]), vp(P[from])), norm_or(sub(vp(P[to]), vp(P[from])), (V){ step, 0 }));
}

static void fit_range(const InkPt *P, int first, int last, const V *tan1, double err2, Curves *out) {
  out->n = 0;
  if (last - first < 1) return;
  fit_cubic(P, first, last, tan1 ? *tan1 : end_tangent(P, first, last), end_tangent(P, last, first), err2, out);
}

static void sample_curve(const Curve *c, const InkPt *P, InkPts *out, int includeEnd, double tEnd) {
  double approx = (distv(c->p0, c->p1) + distv(c->p1, c->p2) + distv(c->p2, c->p3) + distv(c->p0, c->p3)) / 2;
  int n = (int)ceil((approx * tEnd) / SPACING);
  if (n < 1) n = 1;
  for (int k = 0; k < n + (includeEnd ? 1 : 0); k++) {
    double t = ((double)k / n) * tEnd;
    V p = bez(c, t);
    double f = c->first + t * (c->last - c->first);
    int i = (int)floor(f);
    if (i > c->last - 1) i = c->last - 1;
    double v = P[i].v + (P[i + 1].v - P[i].v) * (f - i);
    pts_push(out, (InkPt){ p.x, p.y, v });
  }
}

typedef struct { int *a; int n, cap, head; } Ints;
static void ints_push(Ints *v, int x) {
  if (v->n == v->cap) { v->cap = v->cap ? v->cap * 2 : 16; v->a = realloc(v->a, sizeof(int) * v->cap); }
  v->a[v->n++] = x;
}

struct Fitter {
  int fountain;
  double err2, minLag, maxLag, cornerTurn;
  InkPts res, sm, out;
  double *turns; int turnsCap; // NAN where not worked out yet
  int hasRaw; InkPt raw;
  double carry;
  int checked, fitMark, tailStart;
  Ints corners, pending; // pending: corners not yet frozen, from pending.head
  int hasAnchor; V anchor;
  int hasTan; V tan;
  Curves scratch;
  InkPts tail;
};

Fitter *fitter_new(const InkLook *s) {
  init_weights();
  Fitter *f = calloc(1, sizeof *f);
  f->fountain = ink_fountain(s);
  f->err2 = s->smoothing * s->smoothing;
  f->minLag = fmax(MIN_FREEZE_LAG, s->smoothing * FREEZE_LAG_PER_PX);
  f->maxLag = fmax(f->minLag, fmin(MAX_FREEZE_LAG, s->smoothing * FAR_LAG_PER_PX));
  f->cornerTurn = s->cornerAngle >= 180 ? INFINITY : (s->cornerAngle * M_PI) / 180;
  return f;
}

void fitter_free(Fitter *f) {
  if (!f) return;
  pts_free(&f->res); pts_free(&f->sm); pts_free(&f->out); pts_free(&f->tail);
  free(f->turns); free(f->corners.a); free(f->pending.a); free(f->scratch.c);
  free(f);
}

static void advance(Fitter *f, int final);

void fitter_add(Fitter *f, InkPt p) {
  int had = f->hasRaw;
  InkPt a = f->raw;
  f->raw = p; f->hasRaw = 1;
  if (!had) { pts_push(&f->res, p); return; }
  double seg = distp(a, p);
  if (seg == 0) return;
  double d = SPACING - f->carry;
  for (; d <= seg; d += SPACING) {
    double t = d / seg;
    pts_push(&f->res, (InkPt){ a.x + (p.x - a.x) * t, a.y + (p.y - a.y) * t, a.v + (p.v - a.v) * t });
  }
  f->carry = seg - (d - SPACING);
  advance(f, 0);
}

static double turn_at(Fitter *f, int i) {
  InkPt *P = f->res.p;
  if (i < K || i + K >= f->res.n) return 0;
  if (i >= f->turnsCap) {
    int cap = f->turnsCap ? f->turnsCap : 256;
    while (cap <= i) cap *= 2;
    f->turns = realloc(f->turns, sizeof(double) * cap);
    for (int j = f->turnsCap; j < cap; j++) f->turns[j] = NAN;
    f->turnsCap = cap;
  }
  if (isnan(f->turns[i])) {
    V a = sub(vp(P[i]), vp(P[i - K])), b = sub(vp(P[i + K]), vp(P[i]));
    f->turns[i] = fabs(atan2(a.x * b.y - a.y * b.x, dot(a, b)));
  }
  return f->turns[i];
}

static int is_corner(Fitter *f, int i) {
  double t = turn_at(f, i);
  if (t < f->cornerTurn) return 0;
  int lo = i - K < 0 ? 0 : i - K, hi = i + K < f->res.n - 1 ? i + K : f->res.n - 1;
  for (int j = lo; j <= hi; j++) {
    double tj = turn_at(f, j);
    if (tj > t || (tj == t && j < i)) return 0;
  }
  return 1;
}

static InkPt smoothed_at(Fitter *f, int i, int hi) {
  InkPt *P = f->res.p;
  int *C = f->corners.a;
  int lo = 0, top = hi;
  for (int c = f->corners.n - 1; c >= 0; c--) {
    if (C[c] <= i) { lo = C[c]; break; }
    top = C[c];
  }
  int reach = PRE_RADIUS;
  if (i - lo < reach) reach = i - lo;
  if (top - i < reach) reach = top - i;
  double sx = 0, sy = 0, sw = 0;
  for (int j = -reach; j <= reach; j++) {
    InkPt q = P[i + j];
    double w = pre_w[abs(j)];
    sx += q.x * w; sy += q.y * w; sw += w;
  }
  return (InkPt){ sx / sw, sy / sw, P[i].v };
}

// The points from tailStart to end, the first moved to where the frozen part ends.
static void tail_points(Fitter *f, int end, const InkPt *from_sm, InkPts *pts) {
  pts->n = 0;
  for (int i = f->tailStart; i <= end; i++)
    pts_push(pts, from_sm ? f->sm.p[i] : (i < f->sm.n ? f->sm.p[i] : smoothed_at(f, i, end)));
  if (f->hasAnchor && pts->n) { pts->p[0].x = f->anchor.x; pts->p[0].y = f->anchor.y; }
}

static void freeze_to(Fitter *f, int end, int corner) {
  if (end <= f->tailStart) {
    if (corner) { f->hasTan = 0; f->hasAnchor = 0; }
    return;
  }
  InkPts Pv = { 0 };
  tail_points(f, end, f->sm.p, &Pv);
  InkPt *P = Pv.p;
  int n = Pv.n;
  Curves *curves = &f->scratch;
  fit_range(P, 0, n - 1, f->hasTan ? &f->tan : NULL, f->err2, curves);
  if (corner) {
    for (int k = 0; k < curves->n; k++) sample_curve(&curves->c[k], P, &f->out, 0, 1);
    f->tailStart = end;
    f->hasAnchor = 0;
    f->hasTan = 0;
    pts_free(&Pv);
    return;
  }
  int fi = n - 1, hasHeading = 0;
  double back = 0, turn = 0, heading = 0;
  while (fi > 0) {
    back += distp(P[fi], P[fi - 1]);
    if (fi >= 4 && (n - 1 - fi) % 4 == 0) {
      double h = atan2(P[fi].y - P[fi - 4].y, P[fi].x - P[fi - 4].x);
      if (hasHeading) {
        double d = fabs(h - heading);
        if (d > M_PI) d = 2 * M_PI - d;
        turn += d;
      }
      heading = h; hasHeading = 1;
    }
    fi--;
    if (back >= f->maxLag || (back >= f->minLag && turn >= LOOKAHEAD_TURN)) break;
  }
  if (fi <= 0) { pts_free(&Pv); return; }
  for (int k = 0; k < curves->n; k++) {
    Curve *c = &curves->c[k];
    if (c->last <= fi) { sample_curve(c, P, &f->out, 0, 1); continue; }
    double t = (double)(fi - c->first) / (c->last - c->first);
    sample_curve(c, P, &f->out, 0, t);
    f->anchor = bez(c, t); f->hasAnchor = 1;
    V tn;
    if (norm(bezD1(c, t), &tn)) { f->tan = tn; f->hasTan = 1; }
    break;
  }
  f->tailStart += fi;
  pts_free(&Pv);
}

static void advance(Fitter *f, int final) {
  int n = f->res.n;
  int cornerLimit = final || isinf(f->cornerTurn) ? n : n - 2 * K;
  while (f->checked < cornerLimit) {
    int i = f->checked++;
    if (is_corner(f, i)) { ints_push(&f->corners, i); ints_push(&f->pending, i); }
  }
  int smLimit = final ? n : (f->checked - PRE_RADIUS > 0 ? f->checked - PRE_RADIUS : 0);
  while (f->sm.n < smLimit) pts_push(&f->sm, smoothed_at(f, f->sm.n, final ? n - 1 : BIG));
  while (f->pending.head < f->pending.n && f->pending.a[f->pending.head] < f->sm.n)
    freeze_to(f, f->pending.a[f->pending.head++], 1);
  if (!final && f->sm.n - f->fitMark >= REFIT_EVERY) {
    f->fitMark = f->sm.n;
    freeze_to(f, f->sm.n - 1, 0);
  }
}

int fitter_frozen(const Fitter *f) { return f->out.n; }

// Reduce shallow bows on short crossbars without rotating them or moving
// their endpoints. Fade the correction out before any ink becomes permanent.
#define SHORT_STROKE 128.0
static void balance_stroke(InkPts *pts) {
  if (pts->n < 3 || pts->n > 160) return;
  InkPt *p = pts->p, a = p[0], b = p[pts->n - 1];
  double d = distp(a, b);
  if (d < 8 || d >= SHORT_STROKE) return;
  double nx = (a.y - b.y) / d, ny = (b.x - a.x) / d;
  double length = 0, bow = 0;
  for (int i = 1; i < pts->n; i++) {
    length += distp(p[i-1], p[i]);
    bow = fmax(bow, fabs((p[i].x-a.x)*nx + (p[i].y-a.y)*ny));
  }
  if (length >= SHORT_STROKE || length > d * 1.12) return;
  double gain = 0.78 * fmin(1, (SHORT_STROKE-length)/36) *
                fmin(1, fmax(0, (0.125-bow/d)/0.065)) *
                fmin(1, (1.12-length/d)/0.08);
  for (int i = 1; i < pts->n-1; i++) {
    double delta = gain * ((p[i].x-a.x)*nx + (p[i].y-a.y)*ny);
    p[i].x -= delta*nx;
    p[i].y -= delta*ny;
  }
}

// GoodNotes evens out the hand's wobble along the whole stroke: each point moves to a Gaussian average of
// the line drawn around the same moment, over this many milliseconds. So quick parts such as loops are evened out
// over more of their length than slow, careful ones. The window narrows towards the ends so they stay put.
#define FOUNTAIN_SMOOTH_MS 20.0
#define FOUNTAIN_SMOOTH_END 3.0 // near an end the window is at most the time to that end over this
// When along the stroke point i was drawn, in ms from the start, as far as its speeds (px/ms) tell.
static double *stroke_times(const InkPt *p, int n) {
  double *t = malloc(sizeof(double) * n);
  t[0] = 0;
  for (int i = 1; i < n; i++) t[i] = t[i - 1] + distp(p[i], p[i - 1]) / fmax(0.1, (p[i].v + p[i - 1].v) / 2);
  return t;
}
static void smooth_stroke(InkPts *pts) {
  int n = pts->n;
  if (n < 3) return;
  InkPt *p = pts->p;
  double *t = stroke_times(p, n);
  InkPt *q = malloc(sizeof(InkPt) * n);
  int lo = 0, hi = 0;
  for (int i = 0; i < n; i++) {
    double s = fmin(FOUNTAIN_SMOOTH_MS, fmin(t[i], t[n - 1] - t[i]) / FOUNTAIN_SMOOTH_END);
    q[i] = p[i];
    if (s < 0.05) continue;
    double reach = 3 * s, sx = 0, sy = 0, sw = 0;
    while (t[lo] < t[i] - reach) lo++;
    if (hi < i) hi = i;
    while (hi + 1 < n && t[hi + 1] <= t[i] + reach) hi++;
    for (int j = lo; j <= hi; j++) {
      double d = (t[j] - t[i]) / s, w = exp(-0.5 * d * d);
      sx += w * p[j].x; sy += w * p[j].y; sw += w;
    }
    q[i].x = sx / sw; q[i].y = sy / sw;
  }
  memcpy(p, q, sizeof(InkPt) * n);
  free(q); free(t);
}

// GoodNotes leaves out the hand's last moment before the lift, where it is slowing down or slipping: the stroke
// ends where the pen was this many milliseconds earlier. Strokes too short to spare it keep it.
#define FOUNTAIN_LIFT_MS 10.0
static void trim_lift(InkPts *pts) {
  int n = pts->n;
  if (n < 3) return;
  double *t = stroke_times(pts->p, n), cut = t[n - 1] - FOUNTAIN_LIFT_MS;
  if (t[n - 1] > 3 * FOUNTAIN_LIFT_MS) {
    int i = 1;
    while (i < n - 1 && t[i] <= cut) i++;
    pts->n = i + 1;
  }
  free(t);
}

void fitter_current(Fitter *f, InkPts *pts) {
  int n = f->res.n;
  InkPts *tail = &f->tail;
  tail_points(f, n - 1, NULL, tail);
  if (f->hasRaw && tail->n && distp(f->raw, tail->p[tail->n - 1]) > SPACING * 0.25) pts_push(tail, f->raw);
  pts->n = 0;
  for (int i = 0; i < f->out.n; i++) pts_push(pts, f->out.p[i]);
  // Fit each run between corners not yet frozen.
  int bounds_n = 0, cap = f->pending.n - f->pending.head + 2;
  int *bounds = malloc(sizeof(int) * cap);
  bounds[bounds_n++] = 0;
  for (int k = f->pending.head; k < f->pending.n; k++) if (f->pending.a[k] - f->tailStart > 0) bounds[bounds_n++] = f->pending.a[k] - f->tailStart;
  bounds[bounds_n++] = tail->n - 1;
  for (int b = 0; b < bounds_n - 1; b++) {
    fit_range(tail->p, bounds[b], bounds[b + 1], b == 0 && f->hasTan ? &f->tan : NULL, f->err2, &f->scratch);
    for (int k = 0; k < f->scratch.n; k++) sample_curve(&f->scratch.c[k], tail->p, pts, 0, 1);
  }
  free(bounds);
  if (tail->n) pts_push(pts, tail->p[tail->n - 1]);
  if (f->fountain) { smooth_stroke(pts); balance_stroke(pts); }
}

void fitter_finish(Fitter *f, InkPts *out) {
  if (f->hasRaw && f->res.n && distp(f->raw, f->res.p[f->res.n - 1]) > SPACING * 0.25) pts_push(&f->res, f->raw);
  advance(f, 1);
  int last = f->sm.n - 1;
  freeze_to(f, last, 1);
  pts_push(&f->out, f->sm.p[last]);
  out->n = 0;
  for (int i = 0; i < f->out.n; i++) pts_push(out, f->out.p[i]);
  if (f->fountain) { trim_lift(out); smooth_stroke(out); balance_stroke(out); }
}

void ink_points(const InkPt *raw, int n, const InkLook *look, InkPts *out) {
  out->n = 0;
  if (!n) return;
  Fitter *f = fitter_new(look);
  for (int i = 0; i < n; i++) fitter_add(f, raw[i]);
  fitter_finish(f, out);
  fitter_free(f);
}

static double taper(double t) { return t >= 1 ? 1 : 0.2 + 0.8 * sin((t > 0 ? t : 0) * M_PI / 2); }

// The fountain pen, matched to GoodNotes' fountain pen (sharp tip, least pressure) by replaying real handwriting
// written into it with a mouse through our pen and comparing the ink: an evenly bold line that does not follow speed,
// swelling in from a third of its width where the nib touches down and narrowing back at the lift, along a path
// smoothed by smooth_stroke. Lengths are in pen widths, so every size looks alike.
#define FOUNTAIN_ENTRY 0.35     // where the nib touches down the line is this wide, of its full width
#define FOUNTAIN_ENTRY_LEN 2.0  // ... and reaches full width over this many pen widths
#define FOUNTAIN_EXIT 0.35      // where it lifts off, this wide
#define FOUNTAIN_EXIT_LEN 0.8   // ... narrowing over this many pen widths
#define FOUNTAIN_EASE 0.8       // the shape of both: 1 a quarter sine, lower stays full longer
static double fountain_ease(double t) { return t >= 1 ? 1 : pow(sin(fmax(0, t) * M_PI / 2), FOUNTAIN_EASE); }
// How far from a fountain stroke's end its width can still change: the lift-off narrowing.
static double fountain_exit_len(double size) { return FOUNTAIN_EXIT_LEN * size; }
static void fountain_radii(int n, const double *along, double size, int live, double *r) {
  double total = along[n - 1], base = size / 2;
  // Dots and tiny ticks stay round; the narrowing comes in as the stroke gets longer than the pen is wide.
  double strength = fmin(1, fmax(0, (total / size - 0.5) / 1.5));
  double tStart = fmin(FOUNTAIN_ENTRY_LEN * size, total * 0.4);
  // While the pen is down the ink stays full under it; the end narrows once it lifts.
  double tEnd = live ? 0 : fmin(fountain_exit_len(size), total * 0.4);
  for (int i = 0; i < n; i++) {
    double k = 1;
    if (tStart > 0) k *= 1 - strength * (1 - FOUNTAIN_ENTRY) * (1 - fountain_ease(along[i] / tStart));
    if (tEnd > 0) k *= 1 - strength * (1 - FOUNTAIN_EXIT) * (1 - fountain_ease((total - along[i]) / tEnd));
    r[i] = (float)fmax(MIN_RADIUS, base * k);
  }
}

#define TAPER_LIVE 2 // radii's tapers for a stroke still being drawn: no end taper yet
static double *radii(const InkPt *pts, int n, double size, const InkLook *s, int tapers) {
  double *along = malloc(sizeof(double) * n), *r = malloc(sizeof(double) * n);
  along[0] = 0;
  // Rounded to floats like ink.js's Float32Arrays, so the widths match it exactly.
  for (int i = 1; i < n; i++) along[i] = (float)(along[i - 1] + distp(pts[i], pts[i - 1]));
  if (tapers && ink_fountain(s)) { fountain_radii(n, along, size, tapers == TAPER_LIVE, r); free(along); return r; }
  double total = along[n - 1];
  double ts = tapers ? s->taperStart : 0, te = tapers ? s->taperEnd : 0;
  double tStart = fmin(ts, total * 0.4), tEnd = fmin(te, total * 0.4), taperSum = ts + te;
  double strength = taperSum > 0 ? fmin(1, total / (2 * taperSum)) : 0, base = size / 2;
  for (int i = 0; i < n; i++) {
    double k = 1 - s->thinning * fmin(1, pts[i].v / SPEED_FOR_MAX_THIN);
    if (tStart > 0) k *= 1 - strength * (1 - taper(along[i] / tStart));
    if (tEnd > 0) k *= 1 - strength * (1 - taper((total - along[i]) / tEnd));
    r[i] = (float)fmax(MIN_RADIUS, base * k);
  }
  free(along);
  return r;
}

// Douglas-Peucker on position and radius: the points the outline needs, in order. Returns the count.
static int kept_points(const InkPt *pts, const double *r, int lo, int hi, double tolerance, int *keep) {
  int n = 0;
  keep[n++] = lo;
  if (hi <= lo) return n;
  unsigned char *marked = calloc(hi - lo + 1, 1);
  int *stack = malloc(sizeof(int) * 4 * (hi - lo + 2)), sp = 0;
  marked[hi - lo] = 1;
  stack[sp++] = lo; stack[sp++] = hi;
  while (sp) {
    int b = stack[--sp], a = stack[--sp];
    InkPt A = pts[a], B = pts[b];
    double dx = B.x - A.x, dy = B.y - A.y, len2 = dx * dx + dy * dy, worst = tolerance;
    int at = -1;
    for (int i = a + 1; i < b; i++) {
      double t = len2 ? fmax(0, fmin(1, ((pts[i].x - A.x) * dx + (pts[i].y - A.y) * dy) / len2)) : 0;
      double e = fmax(hypot(A.x + dx * t - pts[i].x, A.y + dy * t - pts[i].y), fabs(r[a] + (r[b] - r[a]) * t - r[i]));
      if (e > worst) { worst = e; at = i; }
    }
    if (at >= 0) { marked[at - lo] = 1; stack[sp++] = a; stack[sp++] = at; stack[sp++] = at; stack[sp++] = b; }
  }
  for (int i = lo + 1; i <= hi; i++) if (marked[i - lo]) keep[n++] = i;
  free(marked); free(stack);
  return n;
}

int ink_outline_points(const InkPt *pts, int n, const InkLook *s, double tolerance, int *idx, double *rout, int cap) {
  if (n < 2) return 0;
  double *r = radii(pts, n, s->size, s, !s->nib);
  int *keep = malloc(sizeof(int) * n), k = kept_points(pts, r, 0, n - 1, tolerance, keep);
  for (int i = 0; i < k && i < cap; i++) { idx[i] = keep[i]; rout[i] = r[keep[i]]; }
  free(keep); free(r);
  return k;
}

static int hull_cmp(const void *a, const void *b) {
  const float *p = a, *q = b;
  return p[0] < q[0] ? -1 : p[0] > q[0] ? 1 : p[1] < q[1] ? -1 : p[1] > q[1];
}
static float cross3(const float *o, const float *a, const float *b) {
  return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
}
// Monotone chain over up to 8 points; writes the hull to out, returns its size.
static int convex_hull(float *pts, int n, float *out) {
  qsort(pts, n, sizeof(float) * 2, hull_cmp);
  float h[34];
  int k = 0;
  for (int i = 0; i < n; i++) {
    while (k >= 2 && cross3(&h[2 * (k - 2)], &h[2 * (k - 1)], &pts[2 * i]) <= 0) k--;
    h[2 * k] = pts[2 * i]; h[2 * k + 1] = pts[2 * i + 1]; k++;
  }
  for (int i = n - 2, t = k + 1; i >= 0; i--) {
    while (k >= t && cross3(&h[2 * (k - 2)], &h[2 * (k - 1)], &pts[2 * i]) <= 0) k--;
    h[2 * k] = pts[2 * i]; h[2 * k + 1] = pts[2 * i + 1]; k++;
  }
  k--; // the last point repeats the first
  memcpy(out, h, sizeof(float) * 2 * k);
  return k;
}

static void nib_quad(const InkPt *p, double len, V u, V w, double hair, float *q) {
  V h = mul(u, len), t = mul(w, hair), c = vp(*p);
  V a = add(add(c, h), t), b = add(sub(c, h), t), d = sub(sub(c, h), t), e = sub(add(c, h), t);
  q[0] = a.x; q[1] = a.y; q[2] = b.x; q[3] = b.y; q[4] = d.x; q[5] = d.y; q[6] = e.x; q[7] = e.y;
}

static void nib_raster(const InkPt *pts, int n, const InkLook *s, int from, int to, double tolerance, Cover *m, Rect clip) {
  if (!n || from >= to) return;
  double half = s->size / 2, hair = fmax(MIN_RADIUS, s->size * (s->nibEdge > 0 ? s->nibEdge : NIB_HAIRLINE));
  double *r = n > 1 ? radii(pts, n, s->size, s, 0) : NULL;
  double a = s->nibAngle * M_PI / 180;
  V u = { cos(a), -sin(a) }, w = { -u.y, u.x };
  int lo = from - 1 > 0 ? from - 1 : 0;
  int *idx = malloc(sizeof(int) * (to - lo + 1));
  int k = r ? kept_points(pts, r, lo, to - 1, tolerance, idx) : (idx[0] = 0, 1);
  float prev[8], next[8], both[16], hull[16];
  nib_quad(&pts[idx[0]], r ? r[idx[0]] : half, u, w, hair, prev);
  if (from == 0) mask_convex(m, prev, 4, clip);
  for (int j = 1; j < k; j++) {
    nib_quad(&pts[idx[j]], r[idx[j]], u, w, hair, next);
    memcpy(both, prev, sizeof prev); memcpy(both + 8, next, sizeof next);
    int hn = convex_hull(both, 8, hull);
    if (hn >= 3) mask_convex(m, hull, hn, clip);
    memcpy(prev, next, sizeof next);
  }
  free(idx); free(r);
}

static void raster(const InkPt *pts, int n, const InkLook *s, int from, int to, double tolerance, Cover *m, Rect clip, int tapers) {
  if (s->nib) { nib_raster(pts, n, s, from, to, tolerance, m, clip); return; }
  if (n < 2) {
    if (n && from == 0) mask_disc(m, pts[0].x, pts[0].y, s->size / 2, clip);
    return;
  }
  if (from >= to) return;
  double *r = radii(pts, n, s->size, s, tapers);
  int lo = from - 1 > 0 ? from - 1 : 0;
  int *idx = malloc(sizeof(int) * (to - lo + 1)), k = kept_points(pts, r, lo, to - 1, tolerance, idx);
  if (k == 1 && idx[0] >= from) mask_disc(m, pts[idx[0]].x, pts[idx[0]].y, r[idx[0]], clip);
  for (int j = 0; j < k - 1; j++) {
    int i = idx[j], q = idx[j + 1];
    mask_capsule(m, pts[i].x, pts[i].y, r[i], pts[q].x, pts[q].y, r[q], clip);
  }
  free(idx); free(r);
}

void ink_raster(const InkPt *pts, int n, const InkLook *s, int from, int to, double tolerance, Cover *m, Rect clip) {
  raster(pts, n, s, from, to, tolerance, m, clip, 1);
}
void ink_raster_live(const InkPt *pts, int n, const InkLook *s, int from, int to, double tolerance, Cover *m, Rect clip) {
  raster(pts, n, s, from, to, tolerance, m, clip, TAPER_LIVE);
}

Rect ink_bounds(const InkPt *pts, int n, const InkLook *s) {
  if (!n) return (Rect){ 0, 0, 0, 0 };
  double minx = pts[0].x, maxx = minx, miny = pts[0].y, maxy = miny;
  for (int i = 1; i < n; i++) {
    minx = fmin(minx, pts[i].x); maxx = fmax(maxx, pts[i].x);
    miny = fmin(miny, pts[i].y); maxy = fmax(maxy, pts[i].y);
  }
  double pad = s->size / 2 + (s->nib ? s->size * (s->nibEdge > 0 ? s->nibEdge : NIB_HAIRLINE) : 0) + 2;
  return rect_around(minx, miny, maxx, maxy, pad);
}

int ink_settled(const InkPt *pts, int n, int frozen, const InkLook *s) {
  int lim = frozen < n - 1 ? frozen : n - 1;
  if (lim <= 0) return 0;
  if (s->nib || (!ink_fountain(s) && !s->taperStart && !s->taperEnd)) return lim;
  double total = 0;
  for (int i = 1; i < n; i++) total += distp(pts[i], pts[i - 1]);
  double needed = fmax(fmax(s->taperStart / 0.4, s->taperEnd / 0.4), 2 * (s->taperStart + s->taperEnd));
  double endLen = s->taperEnd;
  if (ink_fountain(s)) { // its widths only depend on the length so far until the entry's done, and on the exit's
    endLen = fountain_exit_len(s->size);
    // ... and balance_stroke may still straighten anything shorter than SHORT_STROKE.
    needed = fmax(fmax(FOUNTAIN_ENTRY_LEN * s->size, endLen) / 0.4, SHORT_STROKE + SETTLE_MARGIN);
  }
  if (total < needed) return 0;
  double limit = total - endLen - SETTLE_MARGIN, along = 0;
  int k = 0;
  while (k < lim && along <= limit) { k++; along += k < n ? distp(pts[k], pts[k - 1]) : 0; }
  if (ink_fountain(s)) { // smooth_stroke still moves points within 3 of its windows of the line not yet frozen
    double *t = stroke_times(pts, n);
    while (k > 0 && t[k] > t[lim] - 3 * FOUNTAIN_SMOOTH_MS - SETTLE_MS) k--;
    free(t);
  }
  return k;
}
