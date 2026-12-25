/* From what is painted to outlines: the edge of a drawing, as closed curves with as few nodes as
   they need. Straight sides are straight, and corners are corners. */
#ifndef IRO_GFX_TRACE_H
#define IRO_GFX_TRACE_H

#include "gfx/path.h"

/* Where w by h values, by rows, each one at the middle of its place, go over `level`; past them there
   is nothing. The curves are at most about `tol` places from there. What is inside is at the left of
   the ones around it, and at the left of the holes too. */
void trace_edges(const float *v, int w, int h, float level, float tol, Path *out);
/* A closed line of many points, as a hand would draw it: the same with curves. */
void trace_loop(const Pt *pt, int n, float tol, Path *out);

#endif
