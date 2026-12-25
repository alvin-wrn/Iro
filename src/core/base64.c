#include "core/base64.h"

static const char signs[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

char *base64_of(const void *data, size_t n)
{
    const u8 *p = data;
    char *s = mem_alloc((n + 2) / 3 * 4 + 1), *o = s;
    for (size_t i = 0; i < n; i += 3) {
        u32 v = (u32)p[i] << 16 | (i + 1 < n ? (u32)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        *o++ = signs[v >> 18];
        *o++ = signs[v >> 12 & 63];
        *o++ = i + 1 < n ? signs[v >> 6 & 63] : '=';
        *o++ = i + 2 < n ? signs[v & 63] : '=';
    }
    return s;
}

u8 *base64_read(const char *s, size_t *n)
{
    size_t len = strlen(s), at = 0;
    if (len % 4) return NULL;
    u8 *out = mem_alloc(len / 4 * 3 + 1);
    for (size_t i = 0; i < len; i += 4) {
        u32 v = 0;
        int pad = 0;
        for (int k = 0; k < 4; k++) {
            char c = s[i + (size_t)k];
            const char *w = c == '=' ? NULL : strchr(signs, c);
            bool end = c == '=' && k >= 2 && i + 4 == len;
            if ((!w && !end) || (w && pad)) { mem_free(out); return NULL; }
            pad += end;
            v = v << 6 | (w ? (u32)(w - signs) : 0);
        }
        for (int k = 0; k < 3 - pad; k++) out[at++] = (u8)(v >> (16 - 8 * k));
    }
    *n = at;
    return out;
}
