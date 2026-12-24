/* SHA-256, to check every file that is downloaded. */
#ifndef IRO_CORE_SHA256_H
#define IRO_CORE_SHA256_H

#include "core/base.h"

void sha256(const void *data, size_t n, u8 out[32]);
void sha256_hex(const void *data, size_t n, char out[65]);

#endif
