/* The colours a picture is made of: the ones there is most of, and that do not look alike. */
#ifndef IRO_COLOR_PALETTE_H
#define IRO_COLOR_PALETTE_H

#include "core/base.h"

typedef struct Palette Palette;
Palette *palette_new(void);
void palette_add(Palette *p, u32 px);                   /* premultiplied; what is hardly there does not count */
int palette_take(Palette *p, u32 *out, int most);       /* 0xRRGGBB, the most representative first; it leaves it empty of them */
void palette_free(Palette *p);

#endif
