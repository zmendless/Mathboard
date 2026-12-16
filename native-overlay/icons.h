// Mathboard's icons: the Lucide SVGs from ../index.html (built into icon-data.h by gen-icons.sh), read by a small
// SVG path reader and stroked into a coverage mask the way the browser strokes them (round caps and joins).
#ifndef ICONS_H
#define ICONS_H
#include "raster.h"

// Stroke icon `name` into `m`, `size` px square with its top left corner at (x, y), `stroke` of the icon's 24
// units wide (Mathboard's icons use 1.75; its panel's, 2). Returns 0 if there's no such icon.
int icon_stroke(Cover *m, const char *name, float x, float y, float size, float stroke, Rect clip);

// The same icon as polylines in its own 24-unit space, for tests: calls out(x0, y0, x1, y1) for each straight
// piece the curves are flattened into. Returns 0 if there's no such icon.
int icon_segments(const char *name, void (*out)(void *ctx, double x0, double y0, double x1, double y1), void *ctx);

#endif
