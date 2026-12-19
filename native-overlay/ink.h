// A port of Mathboard's ink.js: the fitter that smooths a stroke as it's drawn, and its outline.
#ifndef INK_H
#define INK_H
#include "raster.h"

typedef struct { double x, y, v; } InkPt; // v: the pen's speed there, which can thin the line
typedef struct { InkPt *p; int n, cap; } InkPts;

typedef struct {
  double size, stabilizer, smoothing, cornerAngle, thinning, taperStart, taperEnd;
  int nib; double nibAngle, nibEdge; // nib: a flat calligraphy nib at nibAngle degrees, nibEdge thick
} InkLook;
// A round pen with nibEdge > 0 is the fountain pen, whose widths ink.c works out itself (fountain_radii).
// Zero keeps the marker's profile and the saved drawing layout.
static inline int ink_fountain(const InkLook *s) { return !s->nib && s->nibEdge > 0; }

#define INK_OUTLINE_TOLERANCE 0.05

void pts_push(InkPts *v, InkPt p);
void pts_free(InkPts *v);

typedef struct Fitter Fitter;
Fitter *fitter_new(const InkLook *look);
void fitter_free(Fitter *f);
void fitter_add(Fitter *f, InkPt p);
int fitter_frozen(const Fitter *f); // how many points of fitter_current won't change any more
void fitter_current(Fitter *f, InkPts *out); // the stroke so far, into `out` (reused)
void fitter_finish(Fitter *f, InkPts *out); // the final stroke; the fitter is done after this

// Smooth a whole stroke at once (what Ink.points does).
void ink_points(const InkPt *raw, int n, const InkLook *look, InkPts *out);
// How many leading points of a stroke being drawn are drawn for good (later ones may still change width).
int ink_settled(const InkPt *pts, int n, int frozen, const InkLook *look);
// Draw points [from, to) of a stroke's outline into a mask.
void ink_raster(const InkPt *pts, int n, const InkLook *look, int from, int to, double tolerance, Cover *m, Rect clip);
// The same for a stroke still being drawn: its end isn't tapered yet (the fountain pen's point forms on lifting).
void ink_raster_live(const InkPt *pts, int n, const InkLook *look, int from, int to, double tolerance, Cover *m, Rect clip);
// Where a stroke can draw.
Rect ink_bounds(const InkPt *pts, int n, const InkLook *look);
// The kept points and radii of an outline, for tests: writes up to cap of each, returns the count.
int ink_outline_points(const InkPt *pts, int n, const InkLook *look, double tolerance, int *idx, double *r, int cap);

#endif
