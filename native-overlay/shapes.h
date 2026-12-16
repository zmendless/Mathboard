// A port of Mathboard's shapes.js: recognising a rough sketch as a line, arrow, circle, ellipse, rectangle,
// triangle or polygon. Also how the shapes are drawn (as Mathboard strokes them on its canvas).
#ifndef SHAPES_H
#define SHAPES_H
#include "raster.h"

enum { SHAPE_NONE, SHAPE_LINE, SHAPE_ARROW, SHAPE_CIRCLE, SHAPE_ELLIPSE, SHAPE_RECTANGLE, SHAPE_TRIANGLE, SHAPE_POLYGON };
#define SHAPE_MAX_PTS 72 // an ellipse's points; polygons have at most 6

typedef struct { double x, y; } SPt;
typedef struct { int closed, n; SPt p[SHAPE_MAX_PTS]; } ShapePath;
// A line is one open path; an arrow adds its head, a closed triangle drawn solid; the others are one closed path.
typedef struct { int name, npaths; ShapePath path[2]; } Shape;

const char *shape_name(int name);
// Shapes.recognize: the shape a stroke's points (x, y; `stride` doubles apart) were meant to be, or 0.
int shape_recognize(const double *xy, int n, int stride, Shape *out);
// Shapes.segment: a line or arrow from a to b, its direction squared to the nearest right angle within 6° if `square`.
void shape_segment(int name, SPt a, SPt b, int square, Shape *out);

// Draws a shape `width` wide into a mask, as Mathboard strokes it: round caps and joins, and an arrow's head
// mitred and filled. With `fill`, a closed shape is also filled at FILL_ALPHA (Fill shapes).
#define FILL_ALPHA 0.22
void shape_raster(const Shape *s, double width, int fill, Cover *m, Rect clip);
Rect shape_bounds(const Shape *s, double width);
// Whether (x, y) is within `reach` of the shape's lines.
int shape_hits(const Shape *s, double x, double y, double reach);

#endif
