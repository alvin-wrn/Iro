/* DEFLATE (RFC 1951), for PNG, TIFF and the projects of Iro. */
#ifndef IRO_CORE_DEFLATE_H
#define IRO_CORE_DEFLATE_H

#include "core/str.h"

/* Adds a piece of a stream that ends on a whole byte, so that pieces made by
   several threads can be put one after another. The last one closes the stream. */
void deflate_piece(StrBuf *out, const void *data, size_t n, bool last);
/* False unless the stream is sound and gives exactly n bytes. */
bool inflate_exact(void *out, size_t n, const void *data, size_t size);

/* Whatever can be read of it, up to n bytes: for files that others wrote and that
   may be cut short. */
size_t inflate_some(void *out, size_t n, const void *data, size_t size);

u32 crc32_add(u32 crc, const void *data, size_t n);         /* begin with 0 */
u32 adler32(const void *data, size_t n);
u32 adler32_join(u32 a, u32 b, size_t length_of_b);

#endif
