/* A drawing made of closed curves, one over the other: each piece adds what is in it, or takes it
   out of what is under it. A piece adds when it goes around as the hand of a clock does. */
#ifndef IRO_DOC_PIECES_H
#define IRO_DOC_PIECES_H

#include "doc/form.h"
#include "gfx/raster.h"

bool piece_adds(const Form *f, int loop);
void piece_set(Form *f, int loop, bool adds);
void piece_drop(Form *f, int loop);
int piece_at(const Form *f, double x, double y);        /* the last one that has that place in it, or -1 */
/* Those of a path of somebody else, where holes are what goes the other way around: the larger ones first. */
void pieces_arrange(Form *f);

/* How much of each pixel is in it, over an empty mask: pixel = place * scale + offset. With all the processors. */
void pieces_mask(const Form *f, double scale, double dx, double dy, Mask m);
/* What is seen of its edge, as lines x0 y0 x1 y1. How many there are; only those that fit are written. */
int pieces_edges(const Form *f, float tol, float (*to)[4], int cap);
/* The box of what is seen, and how far from its middle it goes. False: nothing is. */
bool pieces_box(const Form *f, double box[4], double *reach);

#endif
