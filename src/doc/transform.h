/* Turning, flipping and scaling the pixels of a layer. */
#ifndef IRO_DOC_TRANSFORM_H
#define IRO_DOC_TRANSFORM_H

#include "doc/document.h"

typedef enum { TURN_FLIP_H, TURN_FLIP_V, TURN_RIGHT, TURN_LEFT, TURN_HALF, TURN_COUNT } Turn;

/* From a place to where it goes: x = m[0] x + m[1] y + m[2], y = m[3] x + m[4] y + m[5]. The last three
   are 0 unless it is seen in perspective: then both are divided by m[6] x + m[7] y + 1 + m[8], and
   what makes that 0 or less is behind who looks, and is not seen. */
typedef struct { double m[9]; } Affine;

static inline bool affine_bends(const double m[static 9]) { return m[6] != 0 || m[7] != 0 || m[8] != 0; }
static inline bool affine_at(const double m[static 9], double x, double y, double *u, double *v)
{
    double a = m[0] * x + m[1] * y + m[2], b = m[3] * x + m[4] * y + m[5];
    if (affine_bends(m)) {
        double w = m[6] * x + m[7] * y + 1 + m[8];
        if (w < 1e-9) return false;
        a /= w;
        b /= w;
    }
    *u = a;
    *v = b;
    return true;
}
Affine affine_near(const double m[static 9], double x, double y);     /* without perspective, the one that is most like it there */
/* The one that takes the corners of a box there, by rows. False when that is not a shape without dents, or it is nothing. */
bool affine_corners(const int box[4], double to[4][2], Affine *out);

Affine affine_turn(Turn t, const int box[4]);           /* the box keeps its corner on whole pixels, and its middle */
Affine affine_about(double cx, double cy, double degrees, double sx, double sy);       /* clockwise */
Affine affine_after(const Affine *a, const double first[static 9]);     /* first that one, and then a */
bool affine_invert(const Affine *a, Affine *out);

/* The same picture after it, over a canvas of tw by th tiles. smooth: blends
   neighbours; without it each pixel is taken as it is, which is exact for turns. */
Store *store_affine(const Store *s, const Affine *a, bool smooth, int tw, int th);

/* The same, but only of the tiles of `to` that box touches; what it was made of changed there. */
void store_affine_again(const Store *s, Store *to, const Affine *a, bool smooth, const int box[4]);

#endif
