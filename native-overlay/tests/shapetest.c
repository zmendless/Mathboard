// Reads strokes from stdin and prints the shapes the C port of shapes.js sees in them, for compare-shapes.mjs.
// Input per case: "recognize n" then n lines "x y", or "segment name square ax ay bx by".
#include "../shapes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void dump(const Shape *s, int found) {
  if (!found) { printf("none\n"); return; }
  printf("%s %d\n", shape_name(s->name), s->npaths);
  for (int k = 0; k < s->npaths; k++) {
    printf("%d %d\n", s->path[k].closed, s->path[k].n);
    for (int i = 0; i < s->path[k].n; i++) printf("%.17g %.17g\n", s->path[k].p[i].x, s->path[k].p[i].y);
  }
}
int main(void) {
  char what[32];
  while (scanf("%31s", what) == 1) {
    Shape s;
    if (!strcmp(what, "recognize")) {
      int n;
      if (scanf("%d", &n) != 1) return 1;
      double *xy = malloc(sizeof(double) * 2 * (n ? n : 1));
      for (int i = 0; i < n; i++) if (scanf("%lf %lf", &xy[2 * i], &xy[2 * i + 1]) != 2) return 1;
      dump(&s, shape_recognize(xy, n, 2, &s));
      free(xy);
    } else {
      char name[16]; int square; SPt a, b;
      if (scanf("%15s %d %lf %lf %lf %lf", name, &square, &a.x, &a.y, &b.x, &b.y) != 6) return 1;
      shape_segment(!strcmp(name, "arrow") ? SHAPE_ARROW : SHAPE_LINE, a, b, square, &s);
      dump(&s, 1);
    }
  }
  return 0;
}
