/* UTF-8 is the only encoding inside Iro; UTF-16 appears only at the edge with Windows. */
#ifndef IRO_CORE_STR_H
#define IRO_CORE_STR_H

#include "core/base.h"
#include <wchar.h>

/* Decodes one code point and advances *s. Broken bytes give U+FFFD. */
u32 utf8_next(const char **s);
int utf8_put(char *out, u32 cp);

wchar_t *utf8_to_wide(const char *s);       /* free with mem_free */
char *wide_to_utf8(const wchar_t *s);

typedef struct { char *s; size_t n, cap; } StrBuf;
void sb_add(StrBuf *b, const char *s, size_t n);
void sb_puts(StrBuf *b, const char *s);
void sb_printf(StrBuf *b, const char *fmt, ...);
void sb_free(StrBuf *b);

/* Copies, always terminates, and never cuts a character in half. */
void str_copy(char *dst, size_t cap, const char *src);
bool str_eq(const char *a, const char *b);
bool str_starts(const char *s, const char *prefix);
u32 str_hash(const char *s);
bool parse_hex_color(const char *s, u32 *argb);

#endif
