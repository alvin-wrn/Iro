/* The guides of a canvas: straight ones, lines at any angle, and arcs by their radius.

   Distances are in rows of the picture, so that a circle is round and 45 degrees
   are 45 also when pixels are not square: `aspect` is the width of a pixel for a
   height of 1. Angles are in degrees from the right, and grow to the left as the
   hand of a clock does not. */
#ifndef IRO_DOC_GUIDE_H
#define IRO_DOC_GUIDE_H

#include "core/base.h"

typedef enum { GUIDE_STRAIGHT, GUIDE_ANGLED, GUIDE_ARC, GUIDE_SHAPES } GuideShape;

typedef struct {
    bool vertical;                      /* of a straight one, */
    double at;                          /* and where it is, in pixels */
    GuideShape shape;
    double x, y;                        /* a point of the line, or the middle of the arc */
    double angle;                       /* of the line, or where the arc begins */
    double radius, sweep;               /* of the arc: 360 is the whole circle */
    u32 id;                             /* not repeated in its canvas */
    u32 layer;                          /* the one it goes with, or 0 */
} Guide;

/* Within what can be drawn and saved; false when it makes no sense. */
bool guide_tidy(Guide *g);
bool guide_same(const Guide *a, const Guide *b);

/* The nearest place on it, and how far that is. */
double guide_closest(const Guide *g, double aspect, double x, double y, double *px, double *py);
/* Where two of them cross, near a place that is on the first. */
bool guide_cross(const Guide *a, const Guide *b, double aspect, double x, double y, double *px, double *py);
/* The point of an arc at that angle, or of a line at a distance from its own. */
void guide_point(const Guide *g, double aspect, double v, double *px, double *py);
double guide_angle_to(double cx, double cy, double aspect, double x, double y);         /* 0 to 360 */

/* After moving everything with x' = m[0] x + m[1] y + m[2], y' = m[3] x + m[4] y + m[5],
   which has to be a quarter turn or a flip. */
void guide_turn(Guide *g, const double m[6], double aspect);
/* The same with any other: a straight one that is no longer so becomes a line at an angle. */
void guide_move(Guide *g, const double m[6], double aspect);

#endif
