/* From outlines to 8 bit coverage. Used for letters and icons. */
#ifndef IRO_GFX_RASTER_H
#define IRO_GFX_RASTER_H

#include "gfx/path.h"

typedef struct { u8 *px; int w, h, stride; } Mask;

/* Pixel = path * scale + offset. Both add to what the mask already has,
   keeping the greater coverage. */
void raster_fill(const Path *p, float scale_x, float scale_y, float dx, float dy, Mask m);
/* Lines of the given width (in pixels) with round ends and corners. */
void raster_stroke(const Path *p, float width, float scale_x, float scale_y, float dx, float dy, Mask m);

#endif
