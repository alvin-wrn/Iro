/* What Brotli compressed (RFC 7932). */
#ifndef IRO_CORE_BROTLI_H
#define IRO_CORE_BROTLI_H

#include "core/base.h"

/* Everything in it, to be freed with mem_free; NULL when it is broken or has more
   than `most` bytes. words: the dictionary of the format, 122784 bytes. */
u8 *brotli_read(const void *data, size_t size, size_t most, const u8 *words, size_t *n);

#endif
