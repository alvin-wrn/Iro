/* Writes ICC profiles (version 2, the one everything reads) for what is exported. */
#ifndef IRO_COLOR_ICC_H
#define IRO_COLOR_ICC_H

#include "color/print.h"
#include "color/space.h"
#include "core/str.h"

const char *icc_rgb_name(RgbSpace s);
void icc_rgb(StrBuf *out, RgbSpace s);
void icc_grey(StrBuf *out);             /* with the curve of sRGB */
void icc_print(StrBuf *out, Print p);

#endif
