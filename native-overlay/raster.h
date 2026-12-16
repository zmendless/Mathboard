// Anti-aliased coverage masks: a stroke is drawn as the union (max) of discs, tapered capsules and
// convex polygons into an 8-bit mask, which is then blended in its colour onto a layer.
#ifndef RASTER_H
#define RASTER_H
#include <stdint.h>

typedef struct { int x0, y0, x1, y1; } Rect; // half-open: x0 <= x < x1

typedef struct { uint8_t *px; int w, h; } Cover;

static inline int rect_empty(Rect r) { return r.x0 >= r.x1 || r.y0 >= r.y1; }
Rect rect_union(Rect a, Rect b);
Rect rect_meet(Rect a, Rect b);
Rect rect_around(float minx, float miny, float maxx, float maxy, float pad);

// All shapes are clipped to `clip` (and to the mask).
void mask_disc(Cover *m, float cx, float cy, float r, Rect clip);
// The hull of two discs: the segment a-b whose radius goes from ra to rb.
void mask_capsule(Cover *m, float ax, float ay, float ra, float bx, float by, float rb, Rect clip);
// A convex polygon, points in either winding.
void mask_convex(Cover *m, const float *xy, int n, Rect clip);
// A ring between radii r0 and r1.
void mask_ring(Cover *m, float cx, float cy, float r0, float r1, Rect clip);
// A rectangle with corners rounded to `radius`.
void mask_roundrect(Cover *m, float x0, float y0, float x1, float y1, float radius, Rect clip);
void mask_clear(Cover *m, Rect r);
// Shapes drawn from now on cover at most `level` (0-255; 255 at first), so one mask can hold marks of different
// strengths in one colour.
void mask_level(unsigned level);

#endif
