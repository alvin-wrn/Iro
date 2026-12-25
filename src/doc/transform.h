/* Turning, flipping and scaling the pixels of a layer. */
#ifndef IRO_DOC_TRANSFORM_H
#define IRO_DOC_TRANSFORM_H

#include "doc/document.h"

typedef enum { TURN_FLIP_H, TURN_FLIP_V, TURN_RIGHT, TURN_LEFT, TURN_HALF, TURN_COUNT } Turn;

/* From a place to where it goes: x = m[0] x + m[1] y + m[2], y = m[3] x + m[4] y + m[5]. */
typedef struct { double m[6]; } Affine;

Affine affine_turn(Turn t, const int box[4]);           /* the box keeps its corner on whole pixels, and its middle */
Affine affine_about(double cx, double cy, double degrees, double sx, double sy);       /* clockwise */
Affine affine_after(const Affine *a, const double first[6]);     /* first that one, and then a */
bool affine_invert(const Affine *a, Affine *out);

/* The same picture after it, over a canvas of tw by th tiles. smooth: blends
   neighbours; without it each pixel is taken as it is, which is exact for turns. */
Store *store_affine(const Store *s, const Affine *a, bool smooth, int tw, int th);

/* The same, but only of the tiles of `to` that box touches; what it was made of changed there. */
void store_affine_again(const Store *s, Store *to, const Affine *a, bool smooth, const int box[4]);

#endif
