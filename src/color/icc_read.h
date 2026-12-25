/* Reads the ICC profile a picture brings, to turn its pixels into sRGB. */
#ifndef IRO_COLOR_ICC_READ_H
#define IRO_COLOR_ICC_READ_H

#include "core/base.h"

typedef struct IccMap IccMap;
/* channels: 1, 3 or 4, those of the picture. NULL when there is nothing to change:
   it is sRGB already, or it is not understood. */
IccMap *icc_open(const void *data, size_t n, int channels);
IccMap *icc_inks(void);                 /* four inks on coated paper, for those that do not say */
void icc_close(IccMap *m);
/* 0xAARRGGBB, not premultiplied; with four channels 0xKKYYMMCC, and out comes opaque. */
void icc_apply(const IccMap *m, u32 *px, int n);

#endif
