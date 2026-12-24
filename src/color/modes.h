/* The colour modes of a project, and what each lets through.

   Pixels are always kept as sRGB of 8 bits. The mode says what the project is
   for: the picture is shown as that kind of output would give it back, and
   exporting starts from it. */
#ifndef IRO_COLOR_MODES_H
#define IRO_COLOR_MODES_H

#include "color/print.h"

typedef enum { CM_RGB, CM_HSB, CM_CMYK, CM_GRAY, CM_BITMAP, CM_COUNT } ColorMode;

extern const char *const color_mode_ids[CM_COUNT];      /* in files; also "mode.<id>" in the texts */

/* Premultiplied BGRA, in place. */
void color_mode_row(u32 *px, int n, ColorMode mode, Print print);
u32 color_mode_one(u32 argb, ColorMode mode, Print print);     /* not premultiplied */
bool color_mode_changes(ColorMode mode);                        /* false: the row stays as it is */

u8 color_grey(u32 rgb);                 /* the same lightness to the eye */

/* Other ways of naming a colour; everything from 0 to 1. */
void rgb_to_hsl(u32 rgb, float hsl[3], float hue_before);
u32 hsl_to_rgb(const float hsl[3]);

#endif
