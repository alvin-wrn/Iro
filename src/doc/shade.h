/* The silhouette of a layer, to make the shape of a brush from it: how much there is of it in
   each place, with its mask and with what is selected. */
#ifndef IRO_DOC_SHADE_H
#define IRO_DOC_SHADE_H

#include "doc/document.h"
#include "doc/nib.h"

#define SHADE_MOST 512
#define SHADE_NEAR .45                  /* how near its edge a curve usually is, in places */

typedef struct {
    int w, h, box[4];                   /* box: where it is in the canvas, in pixels */
    double aspect;                      /* how wide its pixels are */
    float *much, *has;                  /* by rows, of 1: how opaque it is, and how much of the place is not empty */
} Shade;

/* From any thread, over something that does not change. False when there is nothing there. */
bool shade_take(const Canvas *c, const Layer *l, double aspect, Shade *s);
void shade_free(Shade *s);
Nib *shade_nib(const Shade *s, int columns, int rows);
/* The fewest points that say what it is: a disc needs few, and letters many more. */
void shade_points(const Shade *s, int *columns, int *rows);
/* The same with curves, that is how brushes are made of it: at most about `tol` places from its edge, that is
   as many nodes as they need. 1 of its plane is half of the longest side of the layer. */
Nib *shade_curved(const Shade *s, double tol);
double shade_half(const Shade *s);      /* that half, in pixels: how large 1 of the plane is */
/* From the centre to the farthest of that shape, in pixels, for it to be as large as the layer. */
double shade_reach(const Shade *s, const Nib *n);
/* How much of what is painted with it is not like the layer, of 1. */
double shade_apart(const Shade *s, const Nib *n);

#endif
