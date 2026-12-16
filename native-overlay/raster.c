#include "raster.h"
#include <math.h>
#include <string.h>

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

Rect rect_union(Rect a, Rect b) {
  if (rect_empty(a)) return b;
  if (rect_empty(b)) return a;
  return (Rect){ imin(a.x0, b.x0), imin(a.y0, b.y0), imax(a.x1, b.x1), imax(a.y1, b.y1) };
}

Rect rect_meet(Rect a, Rect b) {
  Rect r = { imax(a.x0, b.x0), imax(a.y0, b.y0), imin(a.x1, b.x1), imin(a.y1, b.y1) };
  if (rect_empty(r)) r = (Rect){ 0, 0, 0, 0 };
  return r;
}

Rect rect_around(float minx, float miny, float maxx, float maxy, float pad) {
  return (Rect){ (int)floorf(minx - pad), (int)floorf(miny - pad), (int)ceilf(maxx + pad) + 1, (int)ceilf(maxy + pad) + 1 };
}

static Rect clip_to(Cover *m, Rect box, Rect clip) {
  return rect_meet(rect_meet(box, clip), (Rect){ 0, 0, m->w, m->h });
}

// Coverage of a pixel whose centre is `d` outside an edge (negative inside).
static inline uint8_t coverage(float d) {
  float c = 0.5f - d;
  return c <= 0 ? 0 : c >= 1 ? 255 : (uint8_t)(c * 255.0f + 0.5f);
}

static unsigned level = 255;
void mask_level(unsigned l) { level = l > 255 ? 255 : l; }

static inline void put(uint8_t *p, uint8_t c) {
  if (level != 255) c = (uint8_t)((c * level + 127) / 255);
  if (c > *p) *p = c;
}

void mask_disc(Cover *m, float cx, float cy, float r, Rect clip) {
  Rect b = clip_to(m, rect_around(cx, cy, cx, cy, r + 1), clip);
  for (int y = b.y0; y < b.y1; y++) {
    uint8_t *row = m->px + (size_t)y * m->w;
    float dy = y + 0.5f - cy;
    for (int x = b.x0; x < b.x1; x++) {
      float dx = x + 0.5f - cx;
      put(row + x, coverage(sqrtf(dx * dx + dy * dy) - r));
    }
  }
}

void mask_ring(Cover *m, float cx, float cy, float r0, float r1, Rect clip) {
  Rect b = clip_to(m, rect_around(cx, cy, cx, cy, r1 + 1), clip);
  for (int y = b.y0; y < b.y1; y++) {
    uint8_t *row = m->px + (size_t)y * m->w;
    float dy = y + 0.5f - cy;
    for (int x = b.x0; x < b.x1; x++) {
      float dx = x + 0.5f - cx, d = sqrtf(dx * dx + dy * dy);
      int c = coverage(d - r1) - coverage(d - r0);
      if (c > 0) put(row + x, (uint8_t)c);
    }
  }
}

void mask_capsule(Cover *m, float ax, float ay, float ra, float bx, float by, float rb, Rect clip) {
  float dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
  if (len2 < 1e-6f) { mask_disc(m, ax, ay, ra > rb ? ra : rb, clip); return; }
  float r = ra > rb ? ra : rb;
  Rect box = clip_to(m, rect_around(fminf(ax, bx), fminf(ay, by), fmaxf(ax, bx), fmaxf(ay, by), r + 1), clip);
  float inv = 1.0f / len2;
  for (int y = box.y0; y < box.y1; y++) {
    uint8_t *row = m->px + (size_t)y * m->w;
    float py = y + 0.5f - ay;
    for (int x = box.x0; x < box.x1; x++) {
      float px = x + 0.5f - ax;
      float t = (px * dx + py * dy) * inv;
      t = t < 0 ? 0 : t > 1 ? 1 : t;
      float ex = px - dx * t, ey = py - dy * t;
      put(row + x, coverage(sqrtf(ex * ex + ey * ey) - (ra + (rb - ra) * t)));
    }
  }
}

void mask_convex(Cover *m, const float *xy, int n, Rect clip) {
  if (n < 3) return;
  float minx = xy[0], maxx = xy[0], miny = xy[1], maxy = xy[1], area = 0;
  for (int i = 0; i < n; i++) {
    float x = xy[2 * i], y = xy[2 * i + 1];
    minx = fminf(minx, x); maxx = fmaxf(maxx, x); miny = fminf(miny, y); maxy = fmaxf(maxy, y);
    int j = (i + 1) % n;
    area += x * xy[2 * j + 1] - xy[2 * j] * y;
  }
  if (fabsf(area) < 1e-6f) return;
  // Each edge as an outward unit normal and offset, so a pixel's distance outside is the largest.
  if (n > 128) n = 128;
  float nx[128], ny[128], off[128];
  float s = area > 0 ? 1.0f : -1.0f;
  for (int i = 0; i < n; i++) {
    int j = (i + 1) % n;
    float ex = xy[2 * j] - xy[2 * i], ey = xy[2 * j + 1] - xy[2 * i + 1], l = sqrtf(ex * ex + ey * ey);
    if (l < 1e-6f) { nx[i] = ny[i] = 0; off[i] = -1e9f; continue; }
    nx[i] = s * ey / l; ny[i] = -s * ex / l;
    off[i] = nx[i] * xy[2 * i] + ny[i] * xy[2 * i + 1];
  }
  Rect box = clip_to(m, rect_around(minx, miny, maxx, maxy, 1), clip);
  for (int y = box.y0; y < box.y1; y++) {
    uint8_t *row = m->px + (size_t)y * m->w;
    float py = y + 0.5f;
    // Where along this row every edge is at least half a pixel away inside, coverage is full: work out that span
    // from each edge's line, and only measure the pixels outside it.
    float lo = -1e9f, hi = 1e9f;
    for (int i = 0; i < n; i++) { // nx * px <= off - ny * py - 0.5
      float c = off[i] - ny[i] * py - 0.5f;
      if (nx[i] > 1e-6f) hi = fminf(hi, c / nx[i]);
      else if (nx[i] < -1e-6f) lo = fmaxf(lo, c / nx[i]);
      else if (c < 0) { lo = 1e9f; hi = -1e9f; }
    }
    int in0 = (int)ceilf(lo - 0.5f), in1 = (int)floorf(hi - 0.5f) + 1; // pixels whose centres are in [lo, hi]
    if (in0 < box.x0) in0 = box.x0;
    if (in1 > box.x1) in1 = box.x1;
    if (in1 < in0) in0 = in1 = box.x1;
    for (int x = box.x0; x < box.x1; x++) {
      if (x == in0 && in1 > in0) { for (; x < in1; x++) put(row + x, 255); if (x >= box.x1) break; }
      float px = x + 0.5f, d = -1e9f;
      for (int i = 0; i < n; i++) { float e = nx[i] * px + ny[i] * py - off[i]; if (e > d) d = e; }
      put(row + x, coverage(d));
    }
  }
}

void mask_roundrect(Cover *m, float x0, float y0, float x1, float y1, float radius, Rect clip) {
  Rect box = clip_to(m, rect_around(x0, y0, x1, y1, 1), clip);
  float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, hx = (x1 - x0) / 2 - radius, hy = (y1 - y0) / 2 - radius;
  for (int y = box.y0; y < box.y1; y++) {
    uint8_t *row = m->px + (size_t)y * m->w;
    float qy = fabsf(y + 0.5f - cy) - hy;
    for (int x = box.x0; x < box.x1; x++) {
      float qx = fabsf(x + 0.5f - cx) - hx;
      float ox = fmaxf(qx, 0), oy = fmaxf(qy, 0);
      put(row + x, coverage(sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - radius));
    }
  }
}

void mask_clear(Cover *m, Rect r) {
  r = rect_meet(r, (Rect){ 0, 0, m->w, m->h });
  for (int y = r.y0; y < r.y1; y++) memset(m->px + (size_t)y * m->w + r.x0, 0, (size_t)(r.x1 - r.x0));
}
