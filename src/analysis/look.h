/* A small copy of what is seen of a canvas, in a space where the distance between two
   colours is what the eye says (OKLab). All that is measured of a composition comes from it. */
#ifndef IRO_ANALYSIS_LOOK_H
#define IRO_ANALYSIS_LOOK_H

#include "doc/document.h"

typedef struct { float v[4]; } Dot;     /* lightness from 0 to 1, the two of the colour, and half of how opaque it is */
typedef struct { int w, h; Dot *dot; u32 *px; } Look;       /* px: 0xAARRGGBB, not premultiplied */

#define LOOK_MOST 512                   /* the longest side */

/* As it is seen: with the shape of the pixels, and what its mode lets through. Without guides. */
Look *look_new(const Canvas *c, double aspect, ColorMode mode, Print print);
Look *look_of(const u32 *px, int w, int h);             /* premultiplied */
void look_free(Look *l);

void oklab_of(u32 rgb, float lab[3]);
u32 oklab_rgb(const float lab[3]);                      /* 0xFFRRGGBB; what cannot be shown loses colour, not lightness */
float dot_far(const Dot *a, const Dot *b);
/* Three boxes one after another: nearly a bell. */
void look_blur(Dot *d, int w, int h, int radius);

#endif
