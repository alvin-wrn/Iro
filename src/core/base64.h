/* Bytes inside of a text. */
#ifndef IRO_CORE_BASE64_H
#define IRO_CORE_BASE64_H

#include "core/base.h"

char *base64_of(const void *data, size_t n);            /* mem_free */
u8 *base64_read(const char *s, size_t *n);              /* mem_free; NULL when it is not that */

#endif
