/* The guides of a canvas: lines at any angle, arcs, and curves through points.

   Distances are in rows of the picture, so that a circle is round and 45 degrees
   are 45 also when pixels are not square: `aspect` is the width of a pixel for a
   height of 1. Angles are in degrees from the right, and grow to the left as the
   hand of a clock does not. */
#ifndef IRO_DOC_GUIDE_H
#define IRO_DOC_GUIDE_H

#include "core/base.h"
#include "platform/win.h"

typedef enum { GUIDE_LINE, GUIDE_ARC, GUIDE_CURVE, GUIDE_SHAPES } GuideShape;
typedef enum {
    CURVE_THROUGH,                      /* goes through all its points */
    CURVE_SMOOTH,                       /* is pulled by them (a cubic B-spline), and only goes through the ends */
    CURVE_BEZIER,                       /* goes through one of every three; the other two pull from it */
    CURVE_KINDS
} CurveKind;
extern const char *const curve_ids[CURVE_KINDS];

typedef double Cubic[4][2];             /* a piece of Bezier curve */

/* What a guide goes through, as many points as wanted. It never changes: moving one of them
   is another curve. So those that are in a hundred steps of the history are there once. */
typedef struct Curve {
    volatile long refs;
    CurveKind kind;
    bool closed;
    int n, pieces;
    double (*pt)[2];
    Cubic *cubic;                       /* the same in pieces */
} Curve;
Curve *curve_new(CurveKind kind, bool closed, double (*pt)[2], int n);    /* NULL when it makes no sense */
Curve *curve_ref(Curve *c);
void curve_free(Curve *c);
bool curve_same(const Curve *a, const Curve *b);

typedef struct {
    GuideShape shape;
    double x, y;                        /* a point of the line, the middle of the arc, or the first point of the curve */
    double angle;                       /* of the line, from 0 to 180, or where the arc begins */
    double radius, sweep;               /* of the arc: 360 is the whole circle */
    double length;                      /* of the line: 0, it has no end; otherwise it begins at x, y, and its angle goes up to 360 */
    Curve *curve;                       /* or NULL. See guide_hold */
    u32 id;                             /* not repeated in its canvas */
    u32 layer;                          /* the one it goes with, or 0 */
    u32 color;                          /* 0xFFRRGGBB, or 0: the usual one */
    char name[48];                      /* empty: it is called by what it is */
    bool hidden, locked;
    bool veiled, barred;                /* the same, because of a group it is in */
} Guide;

/* Guides are copied as any other value; one that is kept, or that is going to be changed by the
   functions below, holds its curve too. */
static inline void guide_hold(const Guide *g) { if (g->curve) curve_ref(g->curve); }
static inline void guide_leave(Guide *g) { curve_free(g->curve); g->curve = NULL; }

static inline bool guide_unseen(const Guide *g) { return g->hidden || g->veiled; }
static inline bool guide_still(const Guide *g) { return g->locked || g->barred; }

/* A line straight up or across, and where: 'x', 'y', or 0 for any other thing. */
char guide_axis(const Guide *g, double *at);    /* only of those without end */
Guide guide_line(double x, double y, double angle);
Guide guide_between(double aspect, double x0, double y0, double x1, double y1);         /* a line from one to the other */
/* The one through three points; false when they are in a line. `whole`: the circle; otherwise from
   the first to the last through the second. */
bool guide_arc_through(double p[3][2], double aspect, bool whole, Guide *g);

/* Within what can be drawn and saved; false when it makes no sense. */
bool guide_tidy(Guide *g);
bool guide_same(const Guide *a, const Guide *b);        /* in place, and in how it is seen */

/* The nearest place on it, and how far that is. */
double guide_closest(const Guide *g, double aspect, double x, double y, double *px, double *py);
/* Where two of them cross, near a place that is on the first. */
bool guide_cross(const Guide *a, const Guide *b, double aspect, double x, double y, double *px, double *py);
/* The point of an arc at that angle, of a line at a distance from its own, or of a curve, from 0 to its pieces. */
void guide_point(const Guide *g, double aspect, double v, double *px, double *py);
double guide_angle_to(double cx, double cy, double aspect, double x, double y);         /* 0 to 360 */

/* The places of a guide that matter: its ends, its middle, those at the four sides of a circle, the
   points of a curve. The magnet pulls to them, and relations hold them. */
enum { KEY_NONE, KEY_START, KEY_END, KEY_MIDDLE, KEY_CENTER, KEY_RIGHT, KEY_TOP, KEY_LEFT, KEY_BOTTOM, KEYS, KEY_POINT = 16 };        /* and from there on, each point */
extern const char *const key_ids[KEYS];
bool guide_key(const Guide *g, double aspect, int key, double *x, double *y);   /* false when it has no such place */
int guide_next_key(const Guide *g, int key);    /* the one after it, from KEY_NONE; again KEY_NONE after the last */
/* Takes one of them there, and the others only when they have to. */
void guide_drag_key(Guide *g, double aspect, int key, double x, double y);

/* After moving everything with x' = m[0] x + m[1] y + m[2], y' = m[3] x + m[4] y + m[5]. A circle stays one. */
void guide_move(Guide *g, const double m[6], double aspect);

/* ---- curves ---- */

void cubic_at(Cubic c, double t, double o[2]);
bool guide_put_points(Guide *g, double (*pt)[2], int n);          /* others for its curve; false: it stays as it was */
/* One more point where the curve is nearest to that place, without changing it if it can be. Its number, or -1. */
int guide_add_point(Guide *g, double aspect, double x, double y);
bool guide_drop_point(Guide *g, int i);         /* false when too few would be left */
/* What drags a point: of a Bezier curve, those around it too. `alone`: the one across does not mirror it. */
void guide_drag_point(Guide *g, int i, double x, double y, bool alone);

#endif
