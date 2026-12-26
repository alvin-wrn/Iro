/* From a line to the outline of what a pen of some width leaves on it. */
#ifndef IRO_GFX_WIDEN_H
#define IRO_GFX_WIDEN_H

#include "gfx/path.h"

typedef enum { END_FLAT, END_ROUND, END_SQUARE } WidenCap;
typedef enum { TURN_MITER, TURN_ROUND, TURN_BEVEL } WidenJoin;

/* Added to `out`, in pieces that go around all the same way and only touch, or are one over the other at
   the inside of a turn: filled together they are the line. tol: how far a round one may be from a circle. */
void path_widen(const Path *p, float width, WidenCap cap, WidenJoin join, float tol, Path *out);

#endif
