/* How JPEG XL writes numbers: groups of contexts that share a code (ANS or prefixes),
   numbers that are half code and half bits, and repeated pieces. */
#ifndef IRO_FILES_JXL_CODES_H
#define IRO_FILES_JXL_CODES_H

#include "core/prefix.h"

typedef struct { u8 split, high, low; } Mixed;                  /* below 1 << split, all of it is code */
typedef struct { u16 own, freq, cut, from; u16 other; } Share;  /* of the alias table of ANS */

typedef struct {
    int contexts, groups, wide;         /* wide: bits of a symbol */
    u8 *map;
    Mixed *mixed;
    Prefix *prefix;                     /* one or the other */
    Share *share;
    bool again;                         /* some are "copy what came before" */
    u32 again_from, again_least;
    Mixed again_mixed;
} Codes;

typedef struct { const Codes *c; Bits *b; u32 state, *past; u32 count, copy, left; int row; } Reader;

bool codes_read(Bits *b, int contexts, Codes *out);
void codes_free(Codes *c);
/* Which group each of n things belongs to. */
bool groups_read(Bits *b, u8 *map, int n, int *groups);

void reader_start(Reader *r, const Codes *c, Bits *b, int row);         /* row: the width of what is read, or 0 */
u32 reader_get(Reader *r, int context);
void reader_end(Reader *r);

static inline i32 signed_of(u32 v) { return (i32)(v >> 1) ^ -(i32)(v & 1); }
static inline int log2_up(u32 v) { int n = 0; while (n < 32 && (1ULL << n) < v) n++; return n; }        /* of 0 and 1: 0 */
static inline int log2_down(u32 v) { return 31 - __builtin_clz(v | 1); }

/* One of four: b bits more than a. */
static inline u32 bits_pick(Bits *b, u32 a0, int b0, u32 a1, int b1, u32 a2, int b2, u32 a3, int b3)
{
    switch (bits_get(b, 2)) {
    case 0: return a0 + bits_get(b, b0);
    case 1: return a1 + bits_get(b, b1);
    case 2: return a2 + bits_get(b, b2);
    default: return a3 + bits_get(b, b3);
    }
}

#endif
