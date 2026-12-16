// A line-by-line port of Mathboard's shapes.js (tests/compare-shapes.mjs checks it against the original), and the
// drawing of shapes. Arithmetic is kept in the same order as the JS, so results match to the last few bits.
#include "shapes.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define DEG (M_PI / 180)
#define RIGHT_ANGLE_SNAP (6 * DEG)
#define AXIS_SNAP (8 * DEG)
#define CIRCLE_RATIO 0.8
#define CORNER_TURN (38 * DEG)
#define CORNER_CONTRAST (25 * DEG)
#define SHARP_CORNER (70 * DEG)
#define RECT_TOLERANCE (32 * DEG)
#define CLOSE_GAP 0.35
#define RETRACE 0.15
#define ELLIPSE_FIT 0.16
#define POLYGON_FIT 0.13
#define POLYGON_BIAS 1.3
#define REST_JITTER 6
#define ARROW_SLOP 0.08
#define HULL_TRIANGLE 0.8
#define HULL_RECT 0.87
#define HULL_ELLIPSE_LO 0.68
#define HULL_ELLIPSE_HI 0.87
#define HULL_ROUND 15
#define HULL_ON_EDGE 0.9
#define HULL_TRACED 0.85

const char *shape_name(int name) {
  static const char *names[] = { "none", "line", "arrow", "circle", "ellipse", "rectangle", "triangle", "polygon" };
  return name >= 0 && name <= SHAPE_POLYGON ? names[name] : "none";
}

// ---- Helpers with JavaScript's semantics ----

static double jround(double x) { return floor(x + 0.5); } // Math.round: halves go up
static double jmin(double a, double b) { return a != a || b != b ? NAN : a < b ? a : b; } // Math.min: NaN wins
static double jmax(double a, double b) { return a != a || b != b ? NAN : a > b ? a : b; }

typedef struct { SPt *p; int n, cap; } Pts;
static void push(Pts *v, SPt p) {
  if (v->n == v->cap) { v->cap = v->cap ? v->cap * 2 : 64; v->p = realloc(v->p, sizeof(SPt) * v->cap); }
  v->p[v->n++] = p;
}
static void pts_from(Pts *v, const SPt *p, int n) { for (int i = 0; i < n; i++) push(v, p[i]); }

static double dist(SPt a, SPt b) { return hypot(a.x - b.x, a.y - b.y); }

static Pts resample(const SPt *P, int n, double step) {
  Pts out = { 0 };
  push(&out, (SPt){ P[0].x, P[0].y });
  double carry = 0;
  for (int i = 1; i < n; i++) {
    SPt a = P[i - 1], b = P[i];
    double seg = dist(a, b);
    if (!seg) continue;
    double d = step - carry;
    for (; d <= seg; d += step) push(&out, (SPt){ a.x + ((b.x - a.x) * d) / seg, a.y + ((b.y - a.y) * d) / seg });
    carry = seg - (d - step);
  }
  SPt last = P[n - 1];
  if (dist(last, out.p[out.n - 1]) > step / 4) push(&out, (SPt){ last.x, last.y });
  return out;
}

static double path_length(const SPt *P, int n) {
  double sum = 0;
  for (int i = 1; i < n; i++) sum = sum + dist(P[i], P[i - 1]);
  return sum;
}

static double seg_dist(SPt p, SPt a, SPt b) {
  double dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
  double t = len2 ? jmax(0, jmin(1, ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2)) : 0;
  return hypot(p.x - a.x - dx * t, p.y - a.y - dy * t);
}

// Douglas-Peucker, keeping the points that matter.
static Pts simplify(const SPt *P, int n, double eps) {
  unsigned char *keep = calloc(n, 1);
  int *stack = malloc(sizeof(int) * 2 * (n + 1)), top = 0;
  keep[0] = keep[n - 1] = 1;
  stack[top++] = 0; stack[top++] = n - 1;
  while (top) {
    int hi = stack[--top], lo = stack[--top];
    double max = -1;
    int at = -1;
    for (int i = lo + 1; i < hi; i++) {
      double d = seg_dist(P[i], P[lo], P[hi]);
      if (d > max) { max = d; at = i; }
    }
    if (max > eps) { keep[at] = 1; stack[top++] = lo; stack[top++] = at; stack[top++] = at; stack[top++] = hi; }
  }
  Pts out = { 0 };
  for (int i = 0; i < n; i++) if (keep[i]) push(&out, P[i]);
  free(keep); free(stack);
  return out;
}

static SPt rotate(SPt v, double a) { return (SPt){ v.x * cos(a) - v.y * sin(a), v.x * sin(a) + v.y * cos(a) }; }

static SPt snap_direction(SPt a, SPt b) {
  double ang = atan2(b.y - a.y, b.x - a.x);
  double nearest = jround(ang / (90 * DEG)) * 90 * DEG;
  if (fabs(ang - nearest) > RIGHT_ANGLE_SNAP) return b;
  double len = dist(a, b);
  return (SPt){ a.x + len * cos(nearest), a.y + len * sin(nearest) };
}

static void closed_shape_of(Shape *out, int name, const SPt *p, int n) {
  out->name = name; out->npaths = 1;
  out->path[0].closed = 1; out->path[0].n = n;
  memcpy(out->path[0].p, p, sizeof(SPt) * n);
}

void shape_segment(int name, SPt a, SPt b, int square, Shape *out) {
  SPt tip = square ? snap_direction(a, b) : b;
  out->name = name; out->npaths = 1;
  out->path[0].closed = 0; out->path[0].n = 2; out->path[0].p[0] = a; out->path[0].p[1] = tip;
  if (name == SHAPE_LINE) return;
  double shaft = dist(a, tip);
  if (shaft < 1) return;
  double len = fmin(26, fmax(10, 0.18 * shaft));
  SPt u = { (a.x - tip.x) / shaft, (a.y - tip.y) / shaft };
  SPt r1 = rotate(u, 28 * DEG), r2 = rotate(u, -28 * DEG);
  // The head is a closed triangle, painted solid. The shaft still ends at the tip, which is the arrow's end.
  out->npaths = 2;
  out->path[1].closed = 1; out->path[1].n = 3;
  out->path[1].p[0] = (SPt){ tip.x + r1.x * len, tip.y + r1.y * len };
  out->path[1].p[1] = tip;
  out->path[1].p[2] = (SPt){ tip.x + r2.x * len, tip.y + r2.y * len };
}

static int line(const SPt *P, int n, double L, Shape *out) {
  SPt a = P[0], b = P[n - 1];
  double chord = dist(a, b);
  if (chord < 0.85 * L) return 0;
  double maxDev = -INFINITY;
  for (int i = 0; i < n; i++) maxDev = jmax(maxDev, seg_dist(P[i], a, b));
  if (maxDev > fmax(4, 0.08 * chord)) return 0;
  shape_segment(SHAPE_LINE, a, b, 1, out);
  return 1;
}

static int arrow(const SPt *P, int n, double L, double diag, Shape *out) {
  Pts V = simplify(P, n, fmax(3, ARROW_SLOP * diag));
  int ok = 0;
  if (V.n >= 3) {
    SPt A = V.p[0], B = V.p[1];
    double shaft = dist(A, B);
    if (!(shaft < 30 || shaft < 0.5 * L)) {
      int far = 0, pointsBack = 0;
      SPt back = { A.x - B.x, A.y - B.y };
      for (int i = 2; i < V.n; i++) {
        SPt h = V.p[i];
        if (dist(h, B) > 0.5 * shaft) far = 1;
        if ((h.x - B.x) * back.x + (h.y - B.y) * back.y > 0 && dist(h, B) > 0.08 * shaft) pointsBack = 1;
      }
      if (!far && pointsBack) { shape_segment(SHAPE_ARROW, A, B, 1, out); ok = 1; }
    }
  }
  free(V.p);
  return ok;
}

// How sharply the path turns at each point, over k points either side; and the median turn.
typedef struct { double *turn, typical; int k; } Turns;
static int cmp_double(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static Turns turns(const SPt *P, int n) {
  Turns T;
  T.k = (int)fmax(3, jround(n * 0.05));
  T.turn = malloc(sizeof(double) * n);
  for (int i = 0; i < n; i++) {
    SPt a = P[(((i - T.k) % n) + n) % n], p = P[i], c = P[(((i + T.k) % n) + n) % n];
    double t = fabs(atan2(c.y - p.y, c.x - p.x) - atan2(p.y - a.y, p.x - a.x));
    T.turn[i] = t > M_PI ? 2 * M_PI - t : t;
  }
  double *sorted = malloc(sizeof(double) * n);
  memcpy(sorted, T.turn, sizeof(double) * n);
  qsort(sorted, n, sizeof(double), cmp_double);
  T.typical = sorted[n >> 1];
  free(sorted);
  return T;
}

static int has_sharp_corner(const SPt *P, int n) {
  Turns T = turns(P, n);
  int sharp = 0;
  for (int i = T.k; i < n - T.k && !sharp; i++) if (T.turn[i] - T.typical >= SHARP_CORNER) sharp = 1;
  free(T.turn);
  return sharp;
}

typedef struct { SPt c, d; } Line;
static Line fit_line(const SPt *pts, int n) {
  Line l = { { 0, 0 }, { 0, 0 } };
  for (int i = 0; i < n; i++) { l.c.x += pts[i].x / n; l.c.y += pts[i].y / n; }
  double sxx = 0, syy = 0, sxy = 0;
  for (int i = 0; i < n; i++) { double dx = pts[i].x - l.c.x, dy = pts[i].y - l.c.y; sxx += dx * dx; syy += dy * dy; sxy += dx * dy; }
  double th = 0.5 * atan2(2 * sxy, sxx - syy);
  l.d = (SPt){ cos(th), sin(th) };
  return l;
}

static int intersect(Line l1, Line l2, SPt *out) {
  double den = l1.d.x * l2.d.y - l1.d.y * l2.d.x;
  if (fabs(den) < 0.2) return 0;
  double t = ((l2.c.x - l1.c.x) * l2.d.y - (l2.c.y - l1.c.y) * l2.d.x) / den;
  *out = (SPt){ l1.c.x + l1.d.x * t, l1.c.y + l1.d.y * t };
  return 1;
}

// The corners of a closed path, if it has 3 to 6 clear ones, each where its neighbouring sides' lines meet.
static int polygon_corners(const SPt *P, int n, SPt *ring) {
  Turns T = turns(P, n);
  int k = T.k, peaks[7], np = 0, ok = 0;
  if (n >= 4 * k) {
    for (int i = 0; i < n && np <= 6; i++) {
      if (T.turn[i] < CORNER_TURN || T.turn[i] - T.typical < CORNER_CONTRAST) continue;
      int isMax = 1;
      for (int j = -k; j <= k && isMax; j++) {
        int o = ((i + j) % n + n) % n;
        if (T.turn[o] > T.turn[i] || (T.turn[o] == T.turn[i] && o < i)) isMax = 0;
      }
      if (isMax) peaks[np++] = i;
    }
    if (np >= 3 && np <= 6) {
      Line sides[6];
      SPt *pts = malloc(sizeof(SPt) * (n + 1));
      for (int s = 0; s < np; s++) {
        int from = peaks[s], to = peaks[(s + 1) % np], len = (to - from + n) % n, trim = (int)floor(len * 0.2), m = 0;
        for (int i = trim; i <= len - trim; i++) pts[m++] = P[(((from + i) % n) + n) % n];
        sides[s] = fit_line(pts, m);
      }
      free(pts);
      for (int s = 0; s < np; s++) if (!intersect(sides[(s + np - 1) % np], sides[s], &ring[s])) ring[s] = P[peaks[s]];
      ok = np;
    }
  }
  free(T.turn);
  return ok;
}

// The part of a stroke that goes round and meets itself, if it does: [*from, *to].
static int close_loop(const SPt *P, int n, double L, double diag, int *lfrom, int *lto) {
  double *cum = malloc(sizeof(double) * n);
  cum[0] = 0;
  for (int i = 1; i < n; i++) cum[i] = cum[i - 1] + dist(P[i], P[i - 1]);
  double touch = fmax(8, 0.04 * diag), best = dist(P[0], P[n - 1]);
  int from = 0, to = n - 1, ok = 0;
  for (int j = 0; j < n && cum[j] <= 0.35 * L; j++)
    for (int i = n - 1; i > j && cum[i] >= 0.55 * L; i--) {
      double d = dist(P[i], P[j]);
      if (d <= touch && d < best) { best = d; from = j; to = i; }
    }
  const SPt *loop = P + from;
  int nloop = to - from + 1;
  double loopLen = cum[to] - cum[from];
  if (best > fmax(16, CLOSE_GAP * loopLen) || loopLen < 1.7 * diag * 0.9) goto done;
  double reach = fmax(12, RETRACE * diag);
  for (int i = 0; i < n; i++) { // what's before and after the loop must go back over it
    if (i >= from && i <= to) continue;
    int near = 0;
    for (int j = 0; j < nloop && !near; j++) near = dist(P[i], loop[j]) <= reach;
    if (!near) goto done;
  }
  {
    Pts closed = { 0 };
    pts_from(&closed, loop, nloop);
    push(&closed, loop[0]);
    Pts ring = resample(closed.p, closed.n, 6);
    free(closed.p);
    int q = ring.n - 1;
    double total = 0;
    for (int i = 0; i < q; i++) {
      SPt a = ring.p[(i + q - 2) % q], m = ring.p[(i + q - 1) % q], c = ring.p[i];
      double t = atan2(c.y - m.y, c.x - m.x) - atan2(m.y - a.y, m.x - a.x);
      if (t > M_PI) t -= 2 * M_PI; else if (t < -M_PI) t += 2 * M_PI;
      total += t;
    }
    free(ring.p);
    if (fabs(total) < 1.5 * M_PI) goto done;
  }
  *lfrom = from; *lto = to; ok = 1;
done:
  free(cum);
  return ok;
}

static double polygon_error(const SPt *P, int n, const SPt *ring, int nr) {
  double sum = 0;
  for (int i = 0; i < n; i++) {
    double m = INFINITY;
    for (int s = 0; s < nr; s++) m = jmin(m, seg_dist(P[i], ring[s], ring[(s + 1) % nr]));
    sum += m;
  }
  return sum / n;
}

static void polygon_shape(const SPt *ring, int n, Shape *out) {
  int right = n == 4;
  for (int i = 0; i < n && right; i++) {
    SPt prev = ring[(i + n - 1) % n], p = ring[i], next = ring[(i + 1) % n];
    double turn = fabs(atan2(next.y - p.y, next.x - p.x) - atan2(p.y - prev.y, p.x - prev.x));
    if (turn > M_PI) turn = 2 * M_PI - turn;
    if (!(fabs(turn - 90 * DEG) < RECT_TOLERANCE)) right = 0;
  }
  if (right) {
    double sx = 0, sy = 0;
    for (int i = 0; i < 4; i++) {
      SPt p = ring[i], q = ring[(i + 1) % 4];
      double a = 4 * atan2(q.y - p.y, q.x - p.x);
      sx += cos(a); sy += sin(a);
    }
    double theta = atan2(sy, sx) / 4;
    if (fabs(theta) < AXIS_SNAP) theta = 0;
    SPt u = { cos(theta), sin(theta) }, v = { -u.y, u.x };
    double u0 = INFINITY, u1 = -INFINITY, v0 = INFINITY, v1 = -INFINITY;
    for (int i = 0; i < 4; i++) {
      double us = ring[i].x * u.x + ring[i].y * u.y, vs = ring[i].x * v.x + ring[i].y * v.y;
      u0 = jmin(u0, us); u1 = jmax(u1, us); v0 = jmin(v0, vs); v1 = jmax(v1, vs);
    }
    SPt c[4] = { { u0 * u.x + v0 * v.x, u0 * u.y + v0 * v.y }, { u1 * u.x + v0 * v.x, u1 * u.y + v0 * v.y },
                 { u1 * u.x + v1 * v.x, u1 * u.y + v1 * v.y }, { u0 * u.x + v1 * v.x, u0 * u.y + v1 * v.y } };
    closed_shape_of(out, SHAPE_RECTANGLE, c, 4);
    return;
  }
  closed_shape_of(out, n == 3 ? SHAPE_TRIANGLE : SHAPE_POLYGON, ring, n);
}

typedef struct { SPt c; double a, b, theta; } Ellipse;

static void ellipse_shape(Ellipse e, Shape *out) {
  double a = e.a, b = e.b, theta = e.theta;
  if (b / a > CIRCLE_RATIO) a = b = (a + b) / 2;
  double quarter = 90 * DEG, nearest = jround(theta / quarter) * quarter;
  if (fabs(theta - nearest) < AXIS_SNAP) theta = nearest;
  SPt pts[72];
  for (int i = 0; i < 72; i++) {
    double t = ((double)i / 72) * 2 * M_PI;
    SPt r = rotate((SPt){ a * cos(t), b * sin(t) }, theta);
    pts[i] = (SPt){ e.c.x + r.x, e.c.y + r.y };
  }
  closed_shape_of(out, a == b ? SHAPE_CIRCLE : SHAPE_ELLIPSE, pts, 72);
}

static SPt mean(const SPt *P, int n) {
  double sx = 0, sy = 0;
  for (int i = 0; i < n; i++) sx = sx + P[i].x;
  for (int i = 0; i < n; i++) sy = sy + P[i].y;
  return (SPt){ sx / n, sy / n };
}

static Ellipse moment_ellipse(const SPt *P, int n) {
  SPt c = mean(P, n);
  double sxx = 0, syy = 0, sxy = 0;
  for (int i = 0; i < n; i++) { double dx = P[i].x - c.x, dy = P[i].y - c.y; sxx += dx * dx; syy += dy * dy; sxy += dx * dy; }
  sxx /= n; syy /= n; sxy /= n;
  double mid = (sxx + syy) / 2, spread = hypot((sxx - syy) / 2, sxy);
  return (Ellipse){ c, sqrt(2 * (mid + spread)), sqrt(2 * fmax(1e-6, mid - spread)), 0.5 * atan2(2 * sxy, sxx - syy) };
}

// A least-squares conic through the points, if it's an ellipse.
static int conic_ellipse(const SPt *P, int n, Ellipse *out) {
  SPt m = mean(P, n);
  double s = 0;
  for (int i = 0; i < n; i++) { double dx = P[i].x - m.x, dy = P[i].y - m.y; s = s + dx * dx + dy * dy; }
  double k = sqrt(s / n);
  if (!k) k = 1;
  double M[5][6] = { { 0 } };
  for (int i = 0; i < n; i++) {
    double x = (P[i].x - m.x) / k, y = (P[i].y - m.y) / k, row[5] = { x * x, x * y, y * y, x, y };
    for (int a = 0; a < 5; a++) { for (int b = 0; b < 5; b++) M[a][b] += row[a] * row[b]; M[a][5] += row[a]; }
  }
  for (int i = 0; i < 5; i++) {
    int piv = i;
    for (int r = i + 1; r < 5; r++) if (fabs(M[r][i]) > fabs(M[piv][i])) piv = r;
    double tmp[6];
    memcpy(tmp, M[i], sizeof tmp); memcpy(M[i], M[piv], sizeof tmp); memcpy(M[piv], tmp, sizeof tmp);
    if (fabs(M[i][i]) < 1e-12) return 0;
    for (int r = 0; r < 5; r++) {
      if (r == i) continue;
      double f = M[r][i] / M[i][i];
      for (int c = i; c < 6; c++) M[r][c] -= f * M[i][c];
    }
  }
  double A = M[0][5] / M[0][0], B = M[1][5] / M[1][1], C = M[2][5] / M[2][2], D = M[3][5] / M[3][3], E = M[4][5] / M[4][4];
  double det = 4 * A * C - B * B;
  if (det <= 0) return 0;
  double x0 = (B * E - 2 * C * D) / det, y0 = (B * D - 2 * A * E) / det;
  double F0 = A * x0 * x0 + B * x0 * y0 + C * y0 * y0 + D * x0 + E * y0 - 1;
  double theta = 0.5 * atan2(B, A - C), cs = cos(theta), sn = sin(theta);
  double Au = A * cs * cs + B * cs * sn + C * sn * sn, Cv = A * sn * sn - B * cs * sn + C * cs * cs;
  if (-F0 / Au <= 0 || -F0 / Cv <= 0) return 0;
  double a = sqrt(-F0 / Au) * k, b = sqrt(-F0 / Cv) * k;
  if (b > a) { double t = a; a = b; b = t; theta += M_PI / 2; }
  *out = (Ellipse){ { m.x + x0 * k, m.y + y0 * k }, a, b, theta };
  return 1;
}

static double ellipse_error(const SPt *P, int n, Ellipse e) {
  double err = 0, meanR = 0, cs = cos(e.theta), sn = sin(e.theta);
  for (int i = 0; i < n; i++) {
    double dx = P[i].x - e.c.x, dy = P[i].y - e.c.y;
    double u = dx * cs + dy * sn, v = -dx * sn + dy * cs;
    double r = hypot(u, v), rho = hypot(u / e.a, v / e.b);
    if (!rho || rho != rho) rho = 1; // || 1
    err += fabs(r - r / rho);
    meanR += r;
  }
  return meanR ? err / meanR : INFINITY;
}

static int closed_shape(const SPt *P, int n, Shape *out) {
  SPt c = mean(P, n);
  double sum = 0;
  for (int i = 0; i < n; i++) sum = sum + dist(P[i], c);
  double meanR = sum / n, ellErr = INFINITY;
  Ellipse ell = { { 0, 0 }, 0, 0, 0 }, cand[2];
  int ncand = 0;
  if (!has_sharp_corner(P, n)) {
    cand[ncand++] = moment_ellipse(P, n);
    if (conic_ellipse(P, n, &cand[ncand])) ncand++;
  }
  for (int i = 0; i < ncand; i++) {
    if (cand[i].a > 1.5 * meanR + 1) continue;
    double err = ellipse_error(P, n, cand[i]);
    if (err < ellErr) { ell = cand[i]; ellErr = err; }
  }
  SPt ring[6];
  int nr = polygon_corners(P, n, ring);
  double polyErr = nr ? polygon_error(P, n, ring, nr) / meanR : INFINITY;
  int ellipseFits = ellErr < ELLIPSE_FIT, polygonFits = polyErr < POLYGON_FIT;
  if (polygonFits && (!ellipseFits || polyErr < POLYGON_BIAS * ellErr)) { polygon_shape(ring, nr, out); return 1; }
  if (ellipseFits) { ellipse_shape(ell, out); return 1; }
  return 0;
}

// ---- Recognising from the convex hull, for sketches that don't meet up neatly ----

static double cross(SPt o, SPt a, SPt b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }
static int cmp_pt(const void *pa, const void *pb) {
  const SPt *a = pa, *b = pb;
  double d = a->x - b->x;
  if (!d) d = a->y - b->y;
  return d < 0 ? -1 : d > 0;
}
static Pts convex_hull(const SPt *P, int n) {
  SPt *pts = malloc(sizeof(SPt) * n), *lower = malloc(sizeof(SPt) * n), *upper = malloc(sizeof(SPt) * n);
  memcpy(pts, P, sizeof(SPt) * n);
  qsort(pts, n, sizeof(SPt), cmp_pt);
  int nl = 0, nu = 0;
  for (int i = 0; i < n; i++) {
    while (nl >= 2 && cross(lower[nl - 2], lower[nl - 1], pts[i]) <= 0) nl--;
    lower[nl++] = pts[i];
  }
  for (int i = n - 1; i >= 0; i--) {
    while (nu >= 2 && cross(upper[nu - 2], upper[nu - 1], pts[i]) <= 0) nu--;
    upper[nu++] = pts[i];
  }
  Pts out = { 0 };
  pts_from(&out, lower, nl - 1);
  pts_from(&out, upper, nu - 1);
  free(pts); free(lower); free(upper);
  return out;
}

static double area(const SPt *H, int n) {
  double s = 0;
  for (int i = 0; i < n; i++) { SPt p = H[i], q = H[(i + 1) % n]; s = s + p.x * q.y - q.x * p.y; }
  return fabs(s) / 2;
}

typedef struct { double A; SPt u, v; double u0, u1, v0, v1; int found; } MinRect;
static MinRect min_rect(const SPt *H, int n) {
  MinRect best = { 0 };
  for (int i = 0; i < n; i++) {
    SPt p = H[i], q = H[(i + 1) % n];
    double len = dist(p, q);
    if (!len) continue;
    SPt u = { (q.x - p.x) / len, (q.y - p.y) / len }, v = { -u.y, u.x };
    double u0 = INFINITY, u1 = -INFINITY, v0 = INFINITY, v1 = -INFINITY;
    for (int j = 0; j < n; j++) {
      double a = H[j].x * u.x + H[j].y * u.y, b = H[j].x * v.x + H[j].y * v.y;
      u0 = jmin(u0, a); u1 = jmax(u1, a); v0 = jmin(v0, b); v1 = jmax(v1, b);
    }
    double A = (u1 - u0) * (v1 - v0);
    if (!best.found || A < best.A) best = (MinRect){ A, u, v, u0, u1, v0, v1, 1 };
  }
  return best;
}

static double largest_triangle(const SPt *H, int n, SPt *t) {
  double best = 0;
  for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) for (int k = j + 1; k < n; k++) {
    SPt tri[3] = { H[i], H[j], H[k] };
    double A = area(tri, 3);
    if (A > best) { best = A; memcpy(t, tri, sizeof tri); }
  }
  return best;
}

static int comes_round(const SPt *P, int n, double L, double diag) {
  if (L < 2 * diag) return 0;
  if (dist(P[0], P[n - 1]) <= 0.45 * diag) return 1;
  double near = fmax(12, 0.12 * diag), *cum = malloc(sizeof(double) * n);
  cum[0] = 0;
  for (int i = 1; i < n; i++) cum[i] = cum[i - 1] + dist(P[i], P[i - 1]);
  SPt end = P[n - 1], start = P[0];
  int back = 0;
  for (int i = 0; i < n && !back; i++) back = (cum[i] < 0.7 * L && dist(P[i], end) <= near) || (cum[i] > 0.3 * L && dist(P[i], start) <= near);
  free(cum);
  return back;
}

// Fits each side's line to the stroke points along its middle, and puts the corners where those lines meet.
static void refit_sides(const SPt *P, int np, SPt *V, int n) {
  Pts side[4] = { { 0 } };
  for (int i = 0; i < np; i++) {
    SPt p = P[i];
    int best = -1;
    double bd = INFINITY, bt = 0;
    for (int s = 0; s < n; s++) {
      SPt a = V[s], b = V[(s + 1) % n];
      double dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
      double t = jmax(0, jmin(1, ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2));
      double d = seg_dist(p, a, b);
      if (d < bd) { bd = d; best = s; bt = t; }
    }
    if (bt > 0.15 && bt < 0.85) push(&side[best], p);
  }
  int enough = 1;
  for (int s = 0; s < n; s++) if (side[s].n < 4) enough = 0;
  if (enough) {
    Line lines[4];
    SPt out[4];
    for (int s = 0; s < n; s++) lines[s] = fit_line(side[s].p, side[s].n);
    int all = 1;
    for (int s = 0; s < n; s++) if (!intersect(lines[(s + n - 1) % n], lines[s], &out[s])) all = 0;
    if (all) memcpy(V, out, sizeof(SPt) * n);
  }
  for (int s = 0; s < 4; s++) free(side[s].p);
}

static int hull_shape(const SPt *P, int n, double L, double diag, Shape *out) {
  if (!comes_round(P, n, L, diag)) return 0;
  Pts hull = convex_hull(P, n);
  push(&hull, hull.p[0]);
  Pts Hs = simplify(hull.p, hull.n, fmax(1.5, 0.01 * diag));
  free(hull.p);
  SPt *H = Hs.p;
  int nh = Hs.n - 1, ok = 0;
  Pts ring = { 0 };
  if (nh < 3) goto done;
  double Ach = area(H, nh), Pch = 0;
  for (int i = 0; i < nh; i++) Pch = Pch + dist(H[i], H[(i + 1) % nh]);
  if (!Ach || (Pch * Pch) / Ach > 30) goto done;
  double near = fmax(10, 0.1 * diag);
  int onEdge = 0;
  for (int i = 0; i < n; i++) {
    int on = 0;
    for (int j = 0; j < nh && !on; j++) on = seg_dist(P[i], H[j], H[(j + 1) % nh]) <= near;
    onEdge += on;
  }
  if (onEdge < HULL_ON_EDGE * n) goto done;
  H[nh] = H[0];
  ring = resample(H, nh + 1, fmax(3, diag / 60));
  double close = fmax(4, 0.06 * diag);
  int traced = 0;
  for (int i = 0; i < ring.n; i++) {
    int on = 0;
    for (int j = 0; j < n && !on; j++) on = dist(P[j], ring.p[i]) <= close;
    traced += on;
  }
  if (traced < HULL_TRACED * ring.n) goto done;
  MinRect rect = min_rect(H, nh);
  SPt tri[3];
  double triA = largest_triangle(H, nh, tri);
  double fillsRect = Ach / rect.A, fillsTri = triA / Ach, round = (Pch * Pch) / Ach;
  if (fillsTri >= HULL_TRIANGLE) {
    refit_sides(P, n, tri, 3);
    closed_shape_of(out, SHAPE_TRIANGLE, tri, 3);
    ok = 1;
  } else if (fillsRect >= HULL_RECT) {
    SPt c[4] = { { rect.u0 * rect.u.x + rect.v0 * rect.v.x, rect.u0 * rect.u.y + rect.v0 * rect.v.y },
                 { rect.u1 * rect.u.x + rect.v0 * rect.v.x, rect.u1 * rect.u.y + rect.v0 * rect.v.y },
                 { rect.u1 * rect.u.x + rect.v1 * rect.v.x, rect.u1 * rect.u.y + rect.v1 * rect.v.y },
                 { rect.u0 * rect.u.x + rect.v1 * rect.v.x, rect.u0 * rect.u.y + rect.v1 * rect.v.y } };
    refit_sides(P, n, c, 4);
    polygon_shape(c, 4, out);
    ok = 1;
  } else if (fillsRect >= HULL_ELLIPSE_LO && fillsRect < HULL_ELLIPSE_HI && round <= HULL_ROUND) {
    ellipse_shape(moment_ellipse(P, n), out);
    ok = 1;
  }
done:
  free(Hs.p); free(ring.p);
  return ok;
}

int shape_recognize(const double *xy, int count, int stride, Shape *out) {
  if (count < 2) return 0;
  SPt rest = { xy[(size_t)(count - 1) * stride], xy[(size_t)(count - 1) * stride + 1] };
  int last = count - 1;
  // where the pen came to rest, jiggling, counts as one point
  while (last > 0 && hypot(xy[(size_t)(last - 1) * stride] - rest.x, xy[(size_t)(last - 1) * stride + 1] - rest.y) <= REST_JITTER) last--;
  SPt *pts = malloc(sizeof(SPt) * (last + 1));
  for (int i = 0; i < last; i++) pts[i] = (SPt){ xy[(size_t)i * stride], xy[(size_t)i * stride + 1] };
  pts[last] = rest;
  Pts R = resample(pts, last + 1, 2);
  free(pts);
  SPt *P = R.p;
  int n = R.n, found = 0;
  if (n < 6) goto done;
  double L = path_length(P, n), minx = INFINITY, maxx = -INFINITY, miny = INFINITY, maxy = -INFINITY;
  for (int i = 0; i < n; i++) { minx = jmin(minx, P[i].x); maxx = jmax(maxx, P[i].x); miny = jmin(miny, P[i].y); maxy = jmax(maxy, P[i].y); }
  double diag = hypot(maxx - minx, maxy - miny);
  if (L < 24 || diag < 12) goto done;
  int from, to;
  Shape precise;
  int have_precise = close_loop(P, n, L, diag, &from, &to) && closed_shape(P + from, to - from + 1, &precise);
  if (have_precise && precise.name != SHAPE_POLYGON) { *out = precise; found = 1; goto done; }
  found = line(P, n, L, out) || arrow(P, n, L, diag, out) || hull_shape(P, n, L, diag, out);
  if (!found && have_precise) { *out = precise; found = 1; }
done:
  free(R.p);
  if (!found) out->name = SHAPE_NONE;
  return found;
}

// ---- Drawing ----

// A closed path stroked with mitred joins and filled is the path pushed out by half the width (as long as it's
// convex and the mitres are within the canvas's limit of 10, as an arrow's head is).
static void mitred(const ShapePath *p, double half, Cover *m, Rect clip) {
  int n = p->n;
  if (n < 3 || n > 8) return;
  double area2 = 0;
  for (int i = 0; i < n; i++) { SPt a = p->p[i], b = p->p[(i + 1) % n]; area2 += a.x * b.y - b.x * a.y; }
  double s = area2 > 0 ? 1 : -1;
  float xy[16];
  for (int i = 0; i < n; i++) {
    SPt prev = p->p[(i + n - 1) % n], c = p->p[i], next = p->p[(i + 1) % n];
    double ax = c.x - prev.x, ay = c.y - prev.y, bx = next.x - c.x, by = next.y - c.y;
    double la = hypot(ax, ay), lb = hypot(bx, by);
    if (!la || !lb) { xy[2 * i] = (float)c.x; xy[2 * i + 1] = (float)c.y; continue; }
    // outward normals of the two edges, and the mitre along their sum
    double nax = s * ay / la, nay = -s * ax / la, nbx = s * by / lb, nby = -s * bx / lb;
    double mx = nax + nbx, my = nay + nby, dot = (mx * nax + my * nay);
    double k = dot > 1e-9 ? half / dot : half;
    xy[2 * i] = (float)(c.x + mx * k); xy[2 * i + 1] = (float)(c.y + my * k);
  }
  mask_convex(m, xy, n, clip);
}

// A closed path filled: convex ones exactly; others (only a recognised polygon can be) by 4 x 4 samples a pixel,
// counting the winding as the canvas's nonzero fill does.
static void fill_path(const ShapePath *p, Cover *m, Rect clip) {
  int n = p->n;
  if (n < 3) return;
  float xy[2 * SHAPE_MAX_PTS];
  double minx = INFINITY, miny = INFINITY, maxx = -INFINITY, maxy = -INFINITY;
  int pos = 0, neg = 0;
  for (int i = 0; i < n; i++) {
    SPt a = p->p[i], b = p->p[(i + 1) % n], c = p->p[(i + 2) % n];
    double z = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
    if (z > 1e-9) pos = 1; else if (z < -1e-9) neg = 1;
    xy[2 * i] = (float)a.x; xy[2 * i + 1] = (float)a.y;
    minx = fmin(minx, a.x); miny = fmin(miny, a.y); maxx = fmax(maxx, a.x); maxy = fmax(maxy, a.y);
  }
  if (!(pos && neg)) { mask_convex(m, xy, n, clip); return; }
  Rect b = rect_meet(rect_meet(rect_around((float)minx, (float)miny, (float)maxx, (float)maxy, 1), clip), (Rect){ 0, 0, m->w, m->h });
  for (int y = b.y0; y < b.y1; y++) for (int x = b.x0; x < b.x1; x++) {
    int in = 0;
    for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) {
      double px = x + (sx + 0.5) / 4, py = y + (sy + 0.5) / 4;
      int wind = 0;
      for (int i = 0; i < n; i++) {
        SPt a = p->p[i], c = p->p[(i + 1) % n];
        double side = (c.x - a.x) * (py - a.y) - (px - a.x) * (c.y - a.y);
        if (a.y <= py) { if (c.y > py && side > 0) wind++; }
        else if (c.y <= py && side < 0) wind--;
      }
      in += wind != 0;
    }
    if (in) { uint8_t v = (uint8_t)(in * 255 / 16), *d = m->px + (size_t)y * m->w + x; if (v > *d) *d = v; }
  }
}

void shape_raster(const Shape *s, double width, int fill, Cover *m, Rect clip) {
  float r = (float)(width / 2);
  if (fill && s->name != SHAPE_ARROW) { // under the lines, in the same colour (an arrow's head is solid anyway)
    mask_level((unsigned)lround(FILL_ALPHA * 255));
    for (int k = 0; k < s->npaths; k++) if (s->path[k].closed) fill_path(&s->path[k], m, clip);
    mask_level(255);
  }
  for (int k = 0; k < s->npaths; k++) {
    const ShapePath *p = &s->path[k];
    if (s->name == SHAPE_ARROW && p->closed) { mitred(p, width / 2, m, clip); continue; }
    if (p->n == 1) mask_disc(m, (float)p->p[0].x, (float)p->p[0].y, r, clip);
    int segs = p->closed ? p->n : p->n - 1;
    for (int i = 0; i < segs; i++) {
      SPt a = p->p[i], b = p->p[(i + 1) % p->n];
      mask_capsule(m, (float)a.x, (float)a.y, r, (float)b.x, (float)b.y, r, clip);
    }
  }
}

Rect shape_bounds(const Shape *s, double width) {
  double minx = INFINITY, miny = INFINITY, maxx = -INFINITY, maxy = -INFINITY;
  for (int k = 0; k < s->npaths; k++) for (int i = 0; i < s->path[k].n; i++) {
    SPt p = s->path[k].p[i];
    minx = fmin(minx, p.x); miny = fmin(miny, p.y); maxx = fmax(maxx, p.x); maxy = fmax(maxy, p.y);
  }
  if (minx > maxx) return (Rect){ 0, 0, 0, 0 };
  // an arrow's mitred tip reaches out about half the width / sin(28°)
  return rect_around((float)minx, (float)miny, (float)maxx, (float)maxy, (float)(width * (s->name == SHAPE_ARROW ? 1.1 : 0.5) + 2));
}

int shape_hits(const Shape *s, double x, double y, double reach) {
  for (int k = 0; k < s->npaths; k++) {
    const ShapePath *p = &s->path[k];
    if (p->n == 1 && hypot(x - p->p[0].x, y - p->p[0].y) <= reach) return 1;
    int segs = p->closed ? p->n : p->n - 1;
    for (int i = 0; i < segs; i++) if (seg_dist((SPt){ x, y }, p->p[i], p->p[(i + 1) % p->n]) <= reach) return 1;
  }
  return 0;
}
