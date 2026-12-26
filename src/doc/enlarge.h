/* A part of a canvas as it is seen from close: what is not made of pixels, as text, and what was
   painted, are drawn again at that size, with their effects; the rest is seen as it is. */
#ifndef IRO_DOC_ENLARGE_H
#define IRO_DOC_ENLARGE_H

#include "doc/document.h"

/* Is there a layer to be seen that can be drawn at any size? */
bool enlarge_any(const Canvas *c);

typedef struct Enlarged Enlarged;
/* zx, zy: how much bigger. box: the part, in pixels of the big one.
   Of a project that does not change, from any thread but the interface. */
Enlarged *enlarge_new(const Project *p, const Canvas *c, double zx, double zy, const int box[4]);
void enlarge_free(Enlarged *e);
/* Is there anything in that tile that is seen better so? tx, ty: from the corner of the box. */
bool enlarge_has(const Enlarged *e, int tx, int ty);
/* TILE * TILE pixels, premultiplied and as the mode shows them. Several threads can do it at once. */
void enlarge_tile(const Enlarged *e, int tx, int ty, u32 *out);

/* All of one layer with its effects, that many times bigger: *x, *y is where the corner of its first tile is, in pixels of
   the big one. NULL: it is not one that can be drawn at any size, as can says. origin and m: the curves it is drawn from, and
   from there to the canvas; NULL when it was painted. */
bool enlarge_can(const Canvas *c, const Layer *l);
const Origin *enlarge_origin(const Canvas *c, const Layer *l, double m[9]);
Store *enlarge_layer(const Project *p, const Canvas *c, const Layer *l, double k, int *x, int *y);

#endif
