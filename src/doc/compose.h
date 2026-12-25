/* All the layers of a canvas together. */
#ifndef IRO_DOC_COMPOSE_H
#define IRO_DOC_COMPOSE_H

#include "doc/document.h"

/* One layer over what there is in that box of a tile. */
void compose_layer(const Layer *l, int tx, int ty, const int box[4], u32 *out);
bool compose_empty(const Canvas *c, int tx, int ty);    /* nothing but paper there */
/* The box {x0, y0, x1, y1} of a tile, written at the same place of a buffer the
   size of a tile. The pixels come out premultiplied and as the mode shows them. */
void compose_box(const Canvas *c, int tx, int ty, const int box[4], u32 *out, bool paper, ColorMode mode, Print print);

/* Only the layers from one to before another, over what there is; the mode is not in it. */
void compose_some(const Canvas *c, int from, int to, int tx, int ty, const int box[4], u32 *out);
/* Normal, multiply and screen only multiply what is under them and add to it, so any number of
   layers like that can be put together before knowing what goes under. opaque: is that so all over it?
   Only then can it be done with other than normal ones. */
bool compose_can_gather(const Layer *l, bool opaque);
void compose_gather(const Canvas *c, int from, int to, int tx, int ty, u32 *times, u32 *plus);      /* a whole tile of each */
void compose_apply(u32 *px, const u32 *times, const u32 *plus, int n);

/* Miniatures; out holds THUMB * THUMB, in rows as wide as thumb_size says. */
void compose_thumb(const Canvas *c, u32 *out, ColorMode mode, Print print);
void compose_layer_thumb(const Canvas *c, const Store *s, u32 *out);
void compose_mask_thumb(const Canvas *c, const Cover *m, u32 *out);

/* The whole canvas in w by h; out holds as many. */
void compose_preview(const Canvas *c, int w, int h, u32 *out, ColorMode mode, Print print);

/* What is there, not premultiplied and before the mode; false outside of it. Only
   while nobody paints, or on a frozen project. */
bool compose_pick(const Canvas *c, int x, int y, u32 *argb);

#endif
