/* A part of a canvas as it is seen from close: what is not made of pixels, as text, is drawn
   again at that size, with its effects; what is made of them is seen as it is. */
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

#endif
