#include "files/jxl/codes.h"
#include "files/webp.h"

#define WHOLE 4096                      /* what the shares of a group add up to */
#define WINDOW (1u << 20)

static Mixed mixed_read(Bits *b, int wide)
{
    Mixed m = { (u8)bits_get(b, log2_up((u32)wide + 1)), 0, 0 };
    if (m.split > wide) { b->over = true; m.split = 0; }
    if (m.split == wide) return m;
    m.high = (u8)bits_get(b, log2_up((u32)m.split + 1));
    if (m.high > m.split) { b->over = true; m.high = 0; return m; }
    m.low = (u8)bits_get(b, log2_up((u32)(m.split - m.high) + 1));
    if (m.high + m.low > m.split) { b->over = true; m.low = 0; }
    return m;
}

static u32 mixed_get(Bits *b, Mixed m, u32 v)
{
    if (v < 1u << m.split) return v;
    u32 in_ = (u32)m.high + m.low, n = m.split - in_ + ((v - (1u << m.split)) >> in_), low = v & ((1u << m.low) - 1);
    if (n > 31) { b->over = true; return 0; }
    v >>= m.low;
    return (((1u << m.high | (v & ((1u << m.high) - 1))) << n | bits_get(b, (int)n)) << m.low) | low;
}

/* ---- shares ---- */

static int small(Bits *b) { if (!bits_get(b, 1)) return 0; int n = (int)bits_get(b, 3); return (1 << n) + (int)bits_get(b, n); }

static bool shares_read(Bits *b, int *count, int most)
{
    if (bits_get(b, 1)) {                               /* one or two */
        int two = (int)bits_get(b, 1), a = small(b), c = two ? small(b) : a;
        if (a >= most || c >= most || (two && a == c)) return false;
        if (!two) { count[a] = WHOLE; return true; }
        count[a] = (int)bits_get(b, 12);
        count[c] = WHOLE - count[a];
        return true;
    }
    if (bits_get(b, 1)) {                               /* all alike */
        int n = small(b) + 1;
        if (n > most) return false;
        for (int i = 0; i < n; i++) count[i] = WHOLE / n + (i < WHOLE % n);
        return true;
    }
    int log = 0;
    while (log < 3 && bits_get(b, 1)) log++;
    int shift = (int)(bits_get(b, log) | 1u << log) - 1, n = small(b) + 3, top = -1, at = -1, total = 0;
    if (shift > 13 || n > most) return false;
    static const u8 lens[14] = { 5, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 6, 7, 7 }, first[14] = { 17, 11, 15, 3, 9, 7, 4, 2, 5, 6, 0, 33, 1, 65 };
    u8 log_of[260] = { 0 };
    int same[260] = { 0 };
    for (int i = 0; i < n; i++) {
        if (b->n < 7) bits_fill(b);
        int k = 0;
        while (k < 13 && (b->v & ((1u << lens[k]) - 1)) != first[k]) k++;
        (void)bits_get(b, lens[k]);
        log_of[i] = (u8)k;
        if (k == 13) { same[i] = small(b) + 5; i += same[i] - 2; continue; }
        if (k > top) { top = k; at = i; }
    }
    if (at < 0 || b->over || (at + 1 < n && log_of[at + 1] == 13)) return false;
    for (int i = 0, prev = 0, left = 0; i < n; i++) {
        if (same[i]) { left = same[i] - 1; prev = i ? count[i - 1] : 0; }
        if (left > 0) { count[i] = prev; left--; }
        else if (i == at || !log_of[i]) continue;
        else {
            int k = log_of[i] - 1, more = imax(0, imin(k, shift - ((12 - k) >> 1)));
            count[i] = k ? (1 << k) + ((int)bits_get(b, more) << (k - more)) : 1;
        }
        total += count[i];
    }
    count[at] = WHOLE - total;
    return total < WHOLE;
}

/* So that a symbol is found in one step: each piece of the range has one or two. */
static void shares_make(const int *count, int wide, Share *s)
{
    int n = 1 << wide, each = WHOLE >> wide, cut[256], more[256], less[256], nm = 0, nl = 0;
    for (int i = 0; i < n; i++) {
        if (count[i] != WHOLE) continue;
        for (int k = 0; k < n; k++) s[k] = (Share){ .own = 0, .freq = WHOLE, .cut = 0, .from = (u16)(each * k), .other = (u16)i };
        return;
    }
    for (int i = 0; i < n; i++) {
        cut[i] = count[i];
        s[i] = (Share){ .own = (u16)count[i], .other = (u16)i };
        if (cut[i] > each) more[nm++] = i; else if (cut[i] < each) less[nl++] = i;
    }
    while (nm && nl) {
        int m = more[--nm], l = less[--nl];
        cut[m] -= each - cut[l];
        s[l].other = (u16)m;
        s[l].from = (u16)cut[m];
        if (cut[m] < each) less[nl++] = m; else if (cut[m] > each) more[nm++] = m;
    }
    for (int i = 0; i < n; i++) {
        if (cut[i] == each) { s[i].other = (u16)i; s[i].from = 0; s[i].cut = 0; }
        else { s[i].from = (u16)(s[i].from - cut[i]); s[i].cut = (u16)cut[i]; }
        s[i].freq = (u16)count[s[i].other];
    }
}

/* ---- groups ---- */

static bool read_codes(Bits *b, int contexts, Codes *c, bool may_repeat);

bool groups_read(Bits *b, u8 *map, int n, int *groups)
{
    bool ok = true;
    if (bits_get(b, 1)) {
        int k = (int)bits_get(b, 2);
        for (int i = 0; i < n; i++) map[i] = (u8)bits_get(b, k);
    } else {
        bool front = bits_get(b, 1);
        Codes c;
        Reader r;
        ok = read_codes(b, 1, &c, n > 2);
        if (ok) {
            reader_start(&r, &c, b, 0);
            for (int i = 0; i < n && ok; i++) { u32 v = reader_get(&r, 0); ok = v < 256 && !b->over; map[i] = (u8)v; }
            reader_end(&r);
        }
        codes_free(&c);
        if (ok && front) {
            u8 list[256];
            for (int i = 0; i < 256; i++) list[i] = (u8)i;
            for (int i = 0; i < n; i++) { int k = map[i]; u8 v = list[k]; memmove(list + 1, list, (size_t)k); map[i] = list[0] = v; }
        }
    }
    *groups = 0;
    for (int i = 0; i < n; i++) *groups = imax(*groups, map[i] + 1);
    return ok && !b->over;
}

void codes_free(Codes *c)
{
    for (int i = 0; c->prefix && i < c->groups; i++) prefix_free(&c->prefix[i]);
    mem_free(c->prefix);
    mem_free(c->share);
    mem_free(c->mixed);
    mem_free(c->map);
    memset(c, 0, sizeof *c);
}

static bool read_codes(Bits *b, int contexts, Codes *c, bool may_repeat)
{
    memset(c, 0, sizeof *c);
    if (bits_get(b, 1)) {
        if (!may_repeat) return false;
        c->again = true;
        c->again_from = bits_pick(b, 224, 0, 512, 0, 4096, 0, 8, 15);
        c->again_least = bits_pick(b, 3, 0, 4, 0, 5, 2, 9, 8);
        c->again_mixed = mixed_read(b, 8);
        contexts++;
    }
    c->contexts = contexts;
    c->groups = 1;
    c->map = mem_alloc((size_t)contexts + 16);          /* a damaged file may ask for some after the last one */
    if (contexts > 1 && !groups_read(b, c->map, contexts, &c->groups)) return false;
    bool prefix = bits_get(b, 1);
    c->wide = prefix ? 15 : 5 + (int)bits_get(b, 2);
    c->mixed = mem_alloc((size_t)c->groups * sizeof *c->mixed);
    for (int i = 0; i < c->groups; i++) c->mixed[i] = mixed_read(b, c->wide);
    if (b->over) return false;
    if (prefix) {
        int size[256];
        c->prefix = mem_alloc((size_t)c->groups * sizeof *c->prefix);
        for (int i = 0; i < c->groups; i++) { size[i] = 1; if (bits_get(b, 1)) { int n = (int)bits_get(b, 4); size[i] = (1 << n) + (int)bits_get(b, n) + 1; } }
        for (int i = 0; i < c->groups; i++) if (size[i] > 1 << 15) return false; else if (size[i] == 1) prefix_one(&c->prefix[i], 0); else if (!prefix_read(b, &c->prefix[i], size[i])) return false;
    } else {
        c->share = mem_alloc(((size_t)c->groups << c->wide) * sizeof *c->share);
        for (int i = 0; i < c->groups; i++) {
            int count[260] = { 0 };
            if (!shares_read(b, count, 1 << c->wide)) return false;
            shares_make(count, c->wide, c->share + ((size_t)i << c->wide));
        }
    }
    return !b->over;
}

bool codes_read(Bits *b, int contexts, Codes *c) { return read_codes(b, contexts, c, true); }

/* ---- reading ---- */

void reader_start(Reader *r, const Codes *c, Bits *b, int row)
{
    *r = (Reader){ .c = c, .b = b, .row = row };
    if (c->share) r->state = bits_get(b, 32);
    if (c->again) r->past = mem_alloc(WINDOW * sizeof *r->past);
}

void reader_end(Reader *r) { mem_free(r->past); r->past = NULL; }

static inline u32 symbol(Reader *r, int group)
{
    const Codes *c = r->c;
    if (c->prefix) return (u32)prefix_get(r->b, &c->prefix[group]);
    u32 low = r->state & (WHOLE - 1), k = low >> (12 - c->wide), at = low & ((1u << (12 - c->wide)) - 1);
    const Share *s = &c->share[((size_t)group << c->wide) + k];
    bool other = at >= s->cut;
    r->state = (other ? s->freq : s->own) * (r->state >> 12) + at + (other ? s->from : 0);
    if (r->state < 1u << 16) r->state = r->state << 16 | bits_get(r->b, 16);
    return other ? s->other : k;
}

u32 reader_get(Reader *r, int context)
{
    const Codes *c = r->c;
    int group = c->map[context];
    if (!c->again) return mixed_get(r->b, c->mixed[group], symbol(r, group));
    u32 v;
    if (!r->left) {
        v = symbol(r, group);
        if (v < c->again_from) { v = mixed_get(r->b, c->mixed[group], v); r->past[r->count++ & (WINDOW - 1)] = v; return v; }
        r->left = mixed_get(r->b, c->again_mixed, v - c->again_from) + c->again_least;
        group = c->map[c->contexts - 1];
        u32 d = mixed_get(r->b, c->mixed[group], symbol(r, group));
        if (r->row) d = d < 120 ? (u32)vp8l_distance((int)d + 1, r->row) : d - 119; else d++;
        if (d > r->count) d = r->count;
        if (d > WINDOW) d = WINDOW;
        if (!d) memset(r->past, 0, (size_t)(r->left < WINDOW ? r->left : WINDOW) * sizeof *r->past);
        r->copy = r->count - d;
        if (!r->left) { r->b->over = true; return 0; }
    }
    v = r->past[r->copy++ & (WINDOW - 1)];
    r->left--;
    r->past[r->count++ & (WINDOW - 1)] = v;
    return v;
}
