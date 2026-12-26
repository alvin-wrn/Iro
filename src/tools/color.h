/* The colour in use, kept as hue, saturation and value so that grey and black do
   not lose their hue. */
#ifndef IRO_TOOLS_COLOR_H
#define IRO_TOOLS_COLOR_H

#include "core/base.h"

typedef struct { float h, s, v; } Hsv;      /* all from 0 to 1 */

u32 hsv_to_rgb(Hsv c);                      /* 0xFFRRGGBB */
Hsv rgb_to_hsv(u32 rgb, Hsv before);        /* keeps from before what has no answer */

Hsv color_hsv(void);
u32 color_rgb(void);
void color_set_hsv(Hsv c);
void color_set_rgb(u32 rgb);
u32 color_other(void);                      /* the second colour */
void color_swap(void);
void color_on_change(void (*fn)(void));     /* who wants what it has chosen to change with it; each one, once */

#endif
