#include "core/prefix.h"

void prefix_free(Prefix *c) { mem_free(c->v); c->v = NULL; }

static u32 back(u32 v, int n) { u32 r = 0; while (n--) { r = r << 1 | (v & 1); v >>= 1; } return r; }

void prefix_make(Prefix *c, const u8 *len, int n)
{
    int count[16] = { 0 }, extra = 0, most = 0;
    u32 next[16], v = 0;
    for (int i = 0; i < n; i++) { count[len[i]]++; most = imax(most, len[i]); }
    count[0] = 0;
    for (int b = 1; b < 16; b++) { v = (v + (u32)count[b - 1]) << 1; next[b] = v; if (b > PREFIX_ROOT) extra += count[b]; }
    int root = c->root = imin(most, PREFIX_ROOT), size = 1 << root;
    /* those that are longer share what comes first, and have a table of 64 more */
    c->v = mem_alloc((size_t)(size + extra * 64) * sizeof *c->v);
    for (int i = 0; i < n; i++) {
        int b = len[i];
        if (!b) continue;
        u32 r = back(next[b]++, b);
        PrefixSlot s = { (u16)i, (u8)b };
        if (b <= root) { for (u32 k = r; k < 1u << root; k += 1u << b) c->v[k] = s; continue; }
        u32 low = r & ((1u << root) - 1);
        if (c->v[low].len != 255) { c->v[low] = (PrefixSlot){ (u16)((size - (1 << root)) / 64), 255 }; size += 64; }
        s.len = (u8)(b - root);
        for (u32 k = r >> root; k < 64; k += 1u << s.len) c->v[(1 << root) + c->v[low].to * 64 + (int)k] = s;
    }
}

void prefix_one(Prefix *c, int symbol)
{
    c->root = 0;
    c->v = mem_alloc(sizeof *c->v);
    c->v[0].to = (u16)symbol;
}

bool prefix_whole(const u8 *len, int n)
{
    int space = 32768;
    for (int i = 0; i < n; i++) if (len[i]) space -= 32768 >> len[i];
    return !space;
}

static bool read_into(Bits *s, Prefix *c, int n, u8 *len)
{
    memset(c, 0, sizeof *c);
    int skip = (int)bits_get(s, 2);
    if (skip == 1) {
        int many = (int)bits_get(s, 2) + 1, wide = 0, sym[4];
        while (1 << wide < n) wide++;
        for (int i = 0; i < many; i++) {
            sym[i] = (int)bits_get(s, wide);
            if (sym[i] >= n) return false;
            for (int k = 0; k < i; k++) if (sym[k] == sym[i]) return false;
        }
        if (many == 1) { prefix_one(c, sym[0]); return !s->over; }
        static const u8 lens[5][4] = { { 1, 1 }, { 1, 2, 2 }, { 2, 2, 2, 2 }, { 1, 2, 3, 3 } };
        const u8 *l = lens[many - 2 + (many == 4 && bits_get(s, 1))];
        for (int i = 0; i < many; i++) len[sym[i]] = l[i];
        prefix_make(c, len, n);
        return !s->over;
    }
    static const u8 order[18] = { 1, 2, 3, 4, 0, 5, 17, 6, 16, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    static const u8 taken[16] = { 2, 2, 2, 3, 2, 2, 2, 4, 2, 2, 2, 3, 2, 2, 2, 4 }, value[16] = { 0, 4, 3, 2, 0, 4, 3, 1, 0, 4, 3, 2, 0, 4, 3, 5 };
    u8 first[18] = { 0 };
    int space = 32, many = 0, which = 0;
    for (int i = skip; i < 18 && space > 0; i++) {
        if (s->n < 4) bits_fill(s);
        u32 k = (u32)s->v & 15;
        (void)bits_get(s, taken[k]);
        first[order[i]] = value[k];
        if (value[k]) { space -= 32 >> value[k]; many++; which = order[i]; }
    }
    if (s->over || (many != 1 && space)) return false;
    Prefix lens = { 0 };
    if (many == 1) prefix_one(&lens, which); else prefix_make(&lens, first, 18);
    int at = 0, prev = 8, run = 0, run_of = -1, used = 0, last = 0;
    space = 32768;
    while (at < n && space > 0 && !s->over) {
        int v = prefix_get(s, &lens);
        if (v < 16) {
            run = 0;
            len[at++] = (u8)v;
            if (v) { prev = v; space -= 32768 >> v; used++; last = at - 1; }
            continue;
        }
        int more = v - 14, of = v == 16 ? prev : 0, old;
        if (run_of != of || !run) { run = 0; run_of = of; }
        old = run;
        if (run > 0) run = (run - 2) << more;
        run += (int)bits_get(s, more) + 3;
        int add = run - old;
        if (at + add > n) { space = -1; break; }
        for (int i = 0; i < add; i++) len[at++] = (u8)of;
        if (of) { space -= add * (32768 >> of); used += add; last = at - 1; }
    }
    prefix_free(&lens);
    if (space || s->over) return false;
    if (used == 1) prefix_one(c, last); else prefix_make(c, len, n);
    return true;
}

bool prefix_read(Bits *b, Prefix *c, int n)
{
    u8 *len = mem_alloc((size_t)n);
    bool ok = read_into(b, c, n, len);
    mem_free(len);
    return ok;
}
