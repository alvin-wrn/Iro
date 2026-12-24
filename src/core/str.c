#include "core/str.h"
#include <stdarg.h>

u32 utf8_next(const char **s)
{
    const u8 *p = (const u8 *)*s;
    u32 c = p[0];
    if (!c) return 0;
    int extra = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (extra < 0) { *s += 1; return 0xFFFD; }
    static const u8 mask[4] = { 0x7F, 0x1F, 0x0F, 0x07 };
    static const u32 least[4] = { 0, 0x80, 0x800, 0x10000 };
    u32 cp = c & mask[extra];
    for (int i = 1; i <= extra; i++) {
        if ((p[i] & 0xC0) != 0x80) { *s += i; return 0xFFFD; }
        cp = cp << 6 | (p[i] & 0x3F);
    }
    *s += extra + 1;
    if (cp < least[extra] || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) return 0xFFFD;
    return cp;
}

int utf8_put(char *o, u32 c)
{
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) {
        o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63));
        return 3;
    }
    o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63));
    o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63));
    return 4;
}

wchar_t *utf8_to_wide(const char *s)
{
    wchar_t *w = mem_alloc((strlen(s) + 1) * sizeof *w), *o = w;
    for (u32 c; (c = utf8_next(&s)) != 0;) {
        if (c >= 0x10000) {
            *o++ = (wchar_t)(0xD800 + ((c - 0x10000) >> 10));
            *o++ = (wchar_t)(0xDC00 + ((c - 0x10000) & 0x3FF));
        } else *o++ = (wchar_t)c;
    }
    *o = 0;
    return w;
}

char *wide_to_utf8(const wchar_t *w)
{
    char *s = mem_alloc(wcslen(w) * 3 + 1), *o = s;
    while (*w) {
        u32 c = (u16)*w++;
        if (c >= 0xD800 && c < 0xDC00 && (u16)*w >= 0xDC00 && (u16)*w < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + ((u16)*w++ - 0xDC00);
        else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
        o += utf8_put(o, c);
    }
    *o = 0;
    return s;
}

void sb_add(StrBuf *b, const char *s, size_t n)
{
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2;
        b->s = mem_realloc(b->s, b->cap);
    }
    if (n) memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}

void sb_puts(StrBuf *b, const char *s) { sb_add(b, s, strlen(s)); }

void sb_printf(StrBuf *b, const char *fmt, ...)
{
    char small[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(small, sizeof small, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n < (int)sizeof small) { sb_add(b, small, (size_t)n); return; }
    char *big = mem_alloc((size_t)n + 1);
    va_start(ap, fmt);
    vsnprintf(big, (size_t)n + 1, fmt, ap);
    va_end(ap);
    sb_add(b, big, (size_t)n);
    mem_free(big);
}

void sb_free(StrBuf *b) { mem_free(b->s); b->s = NULL; b->n = b->cap = 0; }

void str_copy(char *dst, size_t cap, const char *src)
{
    if (!cap) return;
    size_t n = src ? strlen(src) : 0;
    if (n >= cap) {
        n = cap - 1;
        while (n && ((u8)src[n] & 0xC0) == 0x80) n--;
    }
    if (n) memmove(dst, src, n);
    dst[n] = 0;
}

bool str_eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }
bool str_starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }

u32 str_hash(const char *s)
{
    u32 h = 2166136261u;
    while (*s) h = (h ^ (u8)*s++) * 16777619u;
    return h;
}

bool parse_hex_color(const char *s, u32 *argb)
{
    if (*s == '#') s++;
    u32 v = 0;
    int n = 0;
    for (; *s && n < 9; s++, n++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10
              : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : -1;
        if (d < 0) return false;
        v = v << 4 | (u32)d;
    }
    if (n == 3) v = (v >> 8 & 15) * 0x110000 | (v >> 4 & 15) * 0x1100 | (v & 15) * 0x11;
    else if (n == 8) { *argb = v << 24 | v >> 8; return true; }   /* #rrggbbaa */
    else if (n != 6) return false;
    *argb = 0xFF000000u | v;
    return true;
}
