/* Pictures made by others: PNG, JPEG, TIFF, BMP, GIF, WebP and JPEG XL, with our own decoders. */
#ifndef IRO_FILES_PICTURE_H
#define IRO_FILES_PICTURE_H

#include "core/base.h"

/* sRGB, premultiplied BGRA, and already the right way up. */
typedef struct { int w, h; double dpi; u32 *px; } Picture;      /* dpi: 0 when it does not say */

/* From any thread but the interface. False: *why is a key of the texts. The format
   is known by what is inside, not by the name. */
bool picture_read(const void *data, size_t n, Picture *out, const char **why);
bool picture_read_file(const char *path, Picture *out, const char **why);       /* also "archive|name" */
bool picture_read_dib(const void *data, size_t n, Picture *out);                /* from the clipboard: a BMP without its first header */
void picture_free(Picture *p);

bool picture_is_file(const char *path);                 /* by its extension */
#define PICTURE_PATTERNS "*.png;*.jpg;*.jpeg;*.jpe;*.jfif;*.tif;*.tiff;*.bmp;*.dib;*.gif;*.webp;*.jxl"

#endif
