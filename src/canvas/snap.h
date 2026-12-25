/* The magnet. Everything here is in pixels of the picture. */
#ifndef IRO_CANVAS_SNAP_H
#define IRO_CANVAS_SNAP_H

#include "doc/document.h"

/* Where something at a distance d of a line goes, when the magnet reaches `reach`
   and has a force from 0 to 1. Within reach * force it stays on the line; from
   there to the edge of its reach it is pulled less and less, so that nothing
   jumps on the way in or out. */
double snap_pull(double d, double reach, double force);

/* The nearest of: guides, edges and middle, as `assist` says. Moves *v and says
   which line it was, or answers false. skip: a guide that does not count, or -1. */
bool snap_value(const Canvas *c, bool vertical, double reach, int skip, double *v, double *line);

/* A point; and a box {x0, y0, x1, y1} by its sides and its middle: *dx, *dy are
   changed. Both remember the lines that hold, to be drawn. */
void snap_point(const Canvas *c, double reach, float *x, float *y);
void snap_box(const Canvas *c, double reach, const int box[4], double *dx, double *dy);

/* [0] is the vertical line and [1] the horizontal one. */
/* That guide does not pull, while it is the one being moved; -1: all do. */
void snap_ignore(int guide);

typedef struct { bool on[2]; double at[2]; int free_[2]; } SnapHold;      /* free_: 1 + which guide that is not straight, or 0 */
SnapHold snap_hold(void);
void snap_release(void);

#endif
