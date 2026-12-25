/* The two ways WebP keeps pixels, for read_webp.c. */
#ifndef IRO_FILES_WEBP_H
#define IRO_FILES_WEBP_H

#include "core/base.h"

bool vp8_size(const u8 *p, size_t n, int *w, int *h);
bool vp8l_size(const u8 *p, size_t n, int *w, int *h);

/* Into rows of `stride` pixels, 0xAARRGGBB. The first one is always opaque. */
bool vp8_read(const u8 *p, size_t n, u32 *px, int stride);
bool vp8l_read(const u8 *p, size_t n, u32 *px, int stride, bool *alpha);
/* Without its header: how VP8 keeps what is transparent, in the green. */
bool vp8l_read_bare(const u8 *p, size_t n, int w, int h, u32 *px);

/* What a short code of distance means, 1 to 120, in rows of w pixels. JPEG XL has the same ones. */
int vp8l_distance(int code, int w);

#endif
