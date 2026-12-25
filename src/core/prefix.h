/* Bits read from the lowest up, and prefix codes of up to 15 of them. Brotli, WebP
   and JPEG XL are all written this way. */
#ifndef IRO_CORE_PREFIX_H
#define IRO_CORE_PREFIX_H

#include "core/base.h"

#define PREFIX_ROOT 9               /* codes up to this long are found in one step */

/* After the end there are zeros, and over says that somebody took them. */
typedef struct { const u8 *p, *end; u64 v; int n; bool over; } Bits;

static inline void bits_fill(Bits *b)
{
    if (b->end - b->p >= 8) {           /* many at once */
        u64 v;
        memcpy(&v, b->p, 8);
        b->v |= v << b->n;
        int k = (63 - b->n) >> 3;
        b->p += k;
        b->n += k * 8;
        b->v &= (1ULL << b->n) - 1;
        return;
    }
    while (b->n <= 55 && b->p < b->end) { b->v |= (u64)*b->p++ << b->n; b->n += 8; }
}

/* n: up to 32. */
static inline u32 bits_get(Bits *b, int n)
{
    if (b->n < n) { bits_fill(b); if (b->n < n) { b->over = true; b->n = 0; b->v = 0; return 0; } }
    u32 v = (u32)(b->v & ((1ULL << n) - 1));
    b->v >>= n;
    b->n -= n;
    return v;
}

/* Tables one after another; len 255 in the first one: go on in another. */
typedef struct { u16 to; u8 len; } PrefixSlot;
typedef struct { PrefixSlot *v; int root; } Prefix;

void prefix_make(Prefix *c, const u8 *len, int n);      /* the length of each symbol, 0 = it is not there */
void prefix_one(Prefix *c, int symbol);                 /* the only one: it takes no bits */
bool prefix_whole(const u8 *len, int n);                /* every combination of bits means something */
bool prefix_read(Bits *b, Prefix *c, int n);            /* as Brotli writes them, for n symbols */
void prefix_free(Prefix *c);

static inline int prefix_get(Bits *b, const Prefix *c)
{
    if (b->n < 15) bits_fill(b);
    PrefixSlot s = c->v[b->v & ((1u << c->root) - 1)];
    if (s.len == 255) {
        b->v >>= PREFIX_ROOT;
        b->n -= PREFIX_ROOT;
        s = c->v[(1u << PREFIX_ROOT) + s.to * 64u + (b->v & 63)];
    }
    b->v >>= s.len;
    b->n -= s.len;
    if (b->n < 0) { b->over = true; b->n = 0; b->v = 0; }
    return s.to;
}

#endif
