// Reads strokes from stdin and prints what the C port makes of them, for compare.mjs.
// Input per case: "look size stab smooth corner thin tS tE nib nibAngle nibEdge", "n", n lines "x y v".
#include "../ink.h"
#include <stdio.h>
#include <stdlib.h>
static void dump(const char *tag, InkPts *p) {
  printf("%s %d\n", tag, p->n);
  for (int i = 0; i < p->n; i++) printf("%.9g %.9g %.9g\n", p->p[i].x, p->p[i].y, p->p[i].v);
}
int main(void) {
  InkLook L;
  while (scanf(" look %lf %lf %lf %lf %lf %lf %lf %d %lf %lf", &L.size, &L.stabilizer, &L.smoothing, &L.cornerAngle,
               &L.thinning, &L.taperStart, &L.taperEnd, &L.nib, &L.nibAngle, &L.nibEdge) == 10) {
    int n; scanf("%d", &n);
    InkPt *raw = malloc(sizeof(InkPt) * n);
    for (int i = 0; i < n; i++) scanf("%lf %lf %lf", &raw[i].x, &raw[i].y, &raw[i].v);
    Fitter *f = fitter_new(&L);
    InkPts cur = { 0 }, fin = { 0 };
    for (int i = 0; i < n; i++) {
      fitter_add(f, raw[i]);
      if (i % 25 == 24) { fitter_current(f, &cur); dump("current", &cur); printf("frozen %d settled %d\n", fitter_frozen(f), ink_settled(cur.p, cur.n, fitter_frozen(f), &L)); }
    }
    fitter_finish(f, &fin);
    dump("final", &fin);
    int *idx = malloc(sizeof(int) * (fin.n + 1)); double *r = malloc(sizeof(double) * (fin.n + 1));
    int k = ink_outline_points(fin.p, fin.n, &L, INK_OUTLINE_TOLERANCE, idx, r, fin.n + 1);
    printf("kept %d\n", k);
    for (int i = 0; i < k; i++) printf("%d %.9g\n", idx[i], r[i]);
    fitter_free(f); pts_free(&cur); pts_free(&fin); free(raw); free(idx); free(r);
  }
  return 0;
}
