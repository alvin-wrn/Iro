/* The part of SVG that icons and logos of one colour need: path, rect, circle,
   ellipse, line, polyline, polygon, fill and stroke, by attribute, by style or
   by class, inherited through groups. No transforms, gradients or text. */
#ifndef IRO_GFX_SVG_H
#define IRO_GFX_SVG_H

#include "gfx/raster.h"

/* Draws the picture as coverage, filling the mask, which has its shape kept and
   is centred. *color, if given, gets the first colour named in the file, or 0. */
bool svg_mask(const char *text, size_t n, Mask m, u32 *color);

#endif
