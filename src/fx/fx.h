/* The effects of a layer into pixels. From any thread but the interface; the work is
   shared between the workers. */
#ifndef IRO_FX_FX_H
#define IRO_FX_FX_H

#include "doc/document.h"

/* How far from a pixel of the layer its effects can be seen. */
int fx_reach(const Effects *e);
/* Does all of it depend on where the layer ends? Then a change in it is not only seen around. */
bool fx_by_shape(const Effects *e);

/* page: where the canvas is, for what goes with it: x0 y0 x1 y1; NULL, the tiles there are. */
/* All of the layer; NULL when there is no memory for it. Over a canvas of tw by th tiles. */
Store *fx_render(const Store *from, const Effects *e, int tw, int th, const double page[4]);
/* Only the tiles that box touches, and made from what \rom\ has around it. */
Store *fx_part(const Store *from, const Effects *e, const int shape[4], const int box[4], const double page[4]);
/* Only that part, in pixels of the canvas. `shape` is where the layer has something. */
void fx_update(const Store *from, const Effects *e, const int shape[4], Store *to, const int box[4], const double page[4]);

/* Warmth and tint that make that colour a neutral one: that is what white paper is. */
void fx_white(u32 seen, float *warmth, float *tint);

#endif
