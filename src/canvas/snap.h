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

/* What pulls as a point goes before lines: the key places of guides, and the references that are
   seen. Those that are hidden never pull. */

/* A point; and a box {x0, y0, x1, y1} by its sides, its corners and its middle: *dx, *dy are
   changed. Both remember what holds, to be drawn. */
void snap_point(const Canvas *c, double reach, float *x, float *y);
void snap_box(const Canvas *c, double reach, const int box[4], double *dx, double *dy);
/* Several points that move together. */
void snap_points(const Canvas *c, double reach, const double (*pt)[2], int n, double *dx, double *dy);

/* That guide does not pull, while it is the one being moved; -1: all do. And that layer, with those
   that go with it; 0: all do. */
void snap_ignore(int guide);
void snap_ignore_layer(u32 layer);

/* [0] is the vertical line and [1] the horizontal one. */
typedef struct {
    bool on[2];
    double at[2];
    int free_[2];                       /* 1 + which guide that is not straight, or 0; -1: a reference, that is in line */
    Guide line[2];
    bool point;                         /* it is a place of a guide, or a reference that is a point */
    double x, y;
    End end;                            /* what it is on exactly, or its kind is END_KINDS */
} SnapHold;
SnapHold snap_hold(void);
void snap_release(void);
void snap_on(int guide);                /* that guide holds something, whoever put it there; -1: nothing does */

#endif
