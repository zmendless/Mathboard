#include "../ink.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static const InkLook pen = {13, 4, 1.35, 96, 0, 0, 0, 0, 0, 1};

static double width(int length, double speed, double *tip) {
  InkPt points[201];
  int index[201];
  double radii[201], peak = 0;
  for (int i = 0; i <= length; i++) points[i] = (InkPt){i, 0, speed};
  int n = ink_outline_points(points, length+1, &pen, 0.01, index, radii, 201);
  assert(n >= 2);
  for (int i = 0; i < n; i++) peak = fmax(peak, radii[i]);
  *tip = radii[n-1];
  return 2*peak;
}

// Widths of settled ink must not change as the stroke goes on: they're drawn for good.
static void settled_stays(void) {
  InkPt points[400];
  int index[400];
  double before[400], after[400];
  for (int i = 0; i < 400; i++) points[i] = (InkPt){i, 20*sin(i/25.0), 0.4 + 1.2*fabs(sin(i/40.0))};
  int n1 = ink_outline_points(points, 250, &pen, 0, index, before, 400);
  int settled = ink_settled(points, 250, 249, &pen);
  assert(settled > 0);
  int n2 = ink_outline_points(points, 400, &pen, 0, index, after, 400);
  assert(n1 == 250 && n2 == 400);
  for (int i = 0; i < settled; i++) assert(fabs(before[i]-after[i]) < 1e-6);
}

static void arc(double height) {
  Fitter *f = fitter_new(&pen);
  InkPts live = {0}, final = {0};
  for (int i = 0; i <= 60; i++) {
    fitter_add(f, (InkPt){i, height*sin(M_PI*i/60), 1});
    fitter_current(f, &live);
  }
  fitter_finish(f, &final);
  InkPts *paths[] = {&live, &final};
  for (int j = 0; j < 2; j++) {
    InkPts path = *paths[j];
    assert(path.n > 2);
    assert(fabs(path.p[0].x) < 0.01);
    // While drawing the line reaches the pen; once lifted it ends where the pen was 10 ms (here 10 px along the line) before.
    if (j == 0) assert(fabs(path.p[path.n-1].x-60) < 0.5);
    else assert(path.p[path.n-1].x > 48 && path.p[path.n-1].x < 55);
    double peak = 0;
    for (int i = 0; i < path.n; i++) peak = fmax(peak, path.p[i].y);
    if (height == 3) assert(peak < 1.5);
    else assert(peak > 15); // smooth_stroke evens out wobble but keeps a real curve
  }
  fitter_free(f);
  pts_free(&live);
  pts_free(&final);
}

int main(void) {
  double slow, fast, dot;
  // As GoodNotes' fountain pen draws the same handwriting: evenly bold at any speed, ends narrowing to about a third.
  assert(fabs(width(200, 0.2, &slow)-13) < 0.01);
  assert(fabs(width(200, 2.5, &fast)-13) < 0.01);
  assert(slow > 1.9 && slow < 2.7 && fabs(fast-slow) < 0.01);
  // Short crossbars stay fully bold, and dots stay round.
  assert(width(60, 0.2, &slow) > 12.9);
  assert(width(4, 0.2, &dot) > 12.9 && dot > 6);
  settled_stays();
  // Nothing is drawn for good while a short stroke may still be straightened (balance_stroke).
  InkPt line[121];
  for (int i = 0; i <= 120; i++) line[i] = (InkPt){i, 0, 1};
  assert(ink_settled(line, 121, 120, &pen) == 0);
  arc(3);
  arc(20);
  puts("Fountain width, ends, settling, crossbar and curve checks passed");
}
