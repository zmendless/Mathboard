// Text in the system's sans font (what Mathboard's `system-ui` gets), found with fontconfig and drawn with
// FreeType into a coverage mask.
#ifndef TEXT_H
#define TEXT_H
#include "raster.h"

// Finds and opens the fonts; 0 if there are none (text is then left out). Says which in `about`.
int text_init(char *about, int n);
// Draws UTF-8 text at size px (bold: weight 600) in a line `line_h` tall whose top left is (x, y), as CSS centres
// text in its line box; returns how wide it is. With m NULL it only measures.
float text_draw(Cover *m, const char *s, float x, float y, float line_h, float px, int bold, Rect clip);

#endif
