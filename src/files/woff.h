/* Fonts of the web: the same as any other, packed. */
#ifndef IRO_FILES_WOFF_H
#define IRO_FILES_WOFF_H

#include "core/base.h"

/* WOFF and WOFF2 into what font_open_memory understands, to be freed with mem_free.
   NULL when it is not one of them, or is broken. */
u8 *woff_read(const u8 *p, size_t n, size_t *out);

#endif
