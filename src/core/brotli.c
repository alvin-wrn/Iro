#include "core/brotli.h"
#include "core/prefix.h"

typedef struct { Bits b; u8 *out; size_t at, room, most; } In;

static u32 bits(In *s, int n) { return bits_get(&s->b, n); }
static int symbol(In *s, const Prefix *c) { return prefix_get(&s->b, c); }

/* ---- the dictionary, and what may be done to its words ---- */

static const char around[] = "\1 \2, \10 of the \4 of \2s \1.\5 and \4 in \1\"\4 to \2\">\1\n\2. \1]\5 for \3 a \6 that \1\'\6 with \6 from \4 by \1(\6. The \4 on \4 as \4 is \4ing \2\n\t\1:\3ed \2=\"\4 at \3ly \1,\2=\'\5.com/\7. This \5 not \3er \3al \4ful \4ive \5less \4est \4ize \2\xc2\xa0\4ous \5 the \2e ";
/* what goes before, what is done, and what goes after: 0 nothing, 1 to 9 cut the last, 10 one capital, 11 all of them, 12 on cut the first */
static const u8 changes[121][3] = {
    { 49, 0, 49 }, { 49, 0, 0 }, { 0, 0, 0 }, { 49, 12, 49 }, { 49, 10, 0 }, { 49, 0, 47 }, { 0, 0, 49 }, { 4, 0, 0 },
    { 49, 0, 3 }, { 49, 10, 49 }, { 49, 0, 6 }, { 49, 13, 49 }, { 49, 1, 49 }, { 1, 0, 0 }, { 49, 0, 1 }, { 0, 10, 0 },
    { 49, 0, 7 }, { 49, 0, 9 }, { 48, 0, 0 }, { 49, 0, 8 }, { 49, 0, 5 }, { 49, 0, 10 }, { 49, 0, 11 }, { 49, 3, 49 },
    { 49, 0, 13 }, { 49, 0, 14 }, { 49, 14, 49 }, { 49, 2, 49 }, { 49, 0, 15 }, { 49, 0, 16 }, { 0, 10, 49 }, { 49, 0, 12 },
    { 5, 0, 49 }, { 0, 0, 1 }, { 49, 15, 49 }, { 49, 0, 18 }, { 49, 0, 17 }, { 49, 0, 19 }, { 49, 0, 20 }, { 49, 16, 49 },
    { 49, 17, 49 }, { 47, 0, 49 }, { 49, 4, 49 }, { 49, 0, 22 }, { 49, 11, 49 }, { 49, 0, 23 }, { 49, 0, 24 }, { 49, 0, 25 },
    { 49, 7, 49 }, { 49, 1, 26 }, { 49, 0, 27 }, { 49, 0, 28 }, { 0, 0, 12 }, { 49, 0, 29 }, { 49, 20, 49 }, { 49, 18, 49 },
    { 49, 6, 49 }, { 49, 0, 21 }, { 49, 10, 1 }, { 49, 8, 49 }, { 49, 0, 31 }, { 49, 0, 32 }, { 47, 0, 3 }, { 49, 5, 49 },
    { 49, 9, 49 }, { 0, 10, 1 }, { 49, 10, 8 }, { 5, 0, 21 }, { 49, 11, 0 }, { 49, 10, 10 }, { 49, 0, 30 }, { 0, 0, 5 },
    { 35, 0, 49 }, { 47, 0, 2 }, { 49, 10, 17 }, { 49, 0, 36 }, { 49, 0, 33 }, { 5, 0, 0 }, { 49, 10, 21 }, { 49, 10, 5 },
    { 49, 0, 37 }, { 0, 0, 30 }, { 49, 0, 38 }, { 0, 11, 0 }, { 49, 0, 39 }, { 0, 11, 49 }, { 49, 0, 34 }, { 49, 11, 8 },
    { 49, 10, 12 }, { 0, 0, 21 }, { 49, 0, 40 }, { 0, 10, 12 }, { 49, 0, 41 }, { 49, 0, 42 }, { 49, 11, 17 }, { 49, 0, 43 },
    { 0, 10, 5 }, { 49, 11, 10 }, { 0, 0, 34 }, { 49, 10, 33 }, { 49, 0, 44 }, { 49, 11, 5 }, { 45, 0, 49 }, { 0, 0, 33 },
    { 49, 10, 30 }, { 49, 11, 30 }, { 49, 0, 46 }, { 49, 11, 1 }, { 49, 10, 34 }, { 0, 10, 33 }, { 0, 11, 30 }, { 0, 11, 1 },
    { 49, 11, 33 }, { 49, 11, 21 }, { 49, 11, 12 }, { 0, 11, 5 }, { 49, 11, 34 }, { 0, 11, 12 }, { 0, 10, 30 }, { 0, 11, 34 },
    { 0, 10, 34 },
};

static int piece(int i, const char **s)
{
    const char *p = around;
    if (i >= 49) return 0;
    while (i--) p += *p + 1;
    *s = p + 1;
    return *p;
}

static int capital(u8 *p)
{
    if (p[0] < 0xC0) { if (p[0] >= 'a' && p[0] <= 'z') p[0] ^= 32; return 1; }
    if (p[0] < 0xE0) { p[1] ^= 32; return 2; }
    p[2] ^= 5;
    return 3;
}

static int word(u8 *out, const u8 *w, int len, int change)
{
    const u8 *c = changes[change];
    const char *s = around;
    int n = piece(c[0], &s), what = c[1], cut = what >= 12 ? what - 11 : 0;
    memcpy(out, s, (size_t)n);
    if (what && what <= 9) len -= what;
    len -= cut;
    if (len > 0) memcpy(out + n, w + cut, (size_t)len); else len = 0;
    u8 *p = out + n;
    out[n + len] = out[n + len + 1] = 0;
    if (what == 10 && len) capital(p);
    if (what == 11) for (int i = 0; i < len;) i += capital(p + i);
    n += len;
    len = piece(c[2], &s);
    memcpy(out + n, s, (size_t)len);
    return n + len;
}

/* ---- blocks ---- */

typedef struct { int types, type, before; u32 left; Prefix which, length; } Kind;

static int count(In *s) { if (!bits(s, 1)) return 1; int n = (int)bits(s, 3); return (1 << n) + 1 + (int)bits(s, n); }

static u32 block_length(In *s, const Prefix *c)
{
    static const u16 from[26] = { 1, 5, 9, 13, 17, 25, 33, 41, 49, 65, 81, 97, 113, 145, 177, 209, 241, 305, 369, 497, 753, 1265, 2289, 4337, 8433, 16625 };
    static const u8 extra[26] = { 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 7, 8, 9, 10, 11, 12, 13, 24 };
    int k = symbol(s, c);
    return k < 26 ? from[k] + bits(s, extra[k]) : 1;
}

static bool kind_read(In *s, Kind *k)
{
    memset(k, 0, sizeof *k);
    k->types = count(s);
    k->before = 1;
    k->left = 1u << 28;
    if (k->types < 2) return !s->b.over;
    if (!prefix_read(&s->b, &k->which, k->types + 2) || !prefix_read(&s->b, &k->length, 26)) return false;
    k->left = block_length(s, &k->length);
    return !s->b.over;
}

static void step(In *s, Kind *k)
{
    if (k->left == 0 && k->types > 1) {
        int c = symbol(s, &k->which), t = c == 0 ? k->before : c == 1 ? k->type + 1 : c - 2;
        if (t >= k->types) t -= k->types;
        if (t >= k->types) t = 0;
        k->before = k->type;
        k->type = t;
        k->left = block_length(s, &k->length);
    }
    k->left--;
}

static u8 *map_read(In *s, int n, int *trees)
{
    u8 *m = mem_alloc((size_t)n);
    *trees = count(s);
    if (*trees < 2) return m;
    int most = bits(s, 1) ? (int)bits(s, 4) + 1 : 0;
    Prefix c;
    if (!prefix_read(&s->b, &c, *trees + most)) { prefix_free(&c); mem_free(m); return NULL; }
    for (int i = 0; i < n && !s->b.over;) {
        int v = symbol(s, &c);
        if (v && v <= most) { for (int k = (1 << v) + (int)bits(s, v); k > 0; k--) if (i < n) m[i++] = 0; else { s->b.over = true; break; } }
        else m[i++] = (u8)(v ? v - most : 0);
    }
    prefix_free(&c);
    if (bits(s, 1)) {                       /* moved to the front */
        u8 list[256];
        for (int i = 0; i < 256; i++) list[i] = (u8)i;
        for (int i = 0; i < n; i++) {
            int k = m[i];
            u8 v = list[k];
            memmove(list + 1, list, (size_t)k);
            m[i] = list[0] = v;
        }
    }
    return m;
}

static bool room(In *s, size_t n)
{
    if (n > s->most - s->at) return false;
    if (s->at + n <= s->room) return true;
    s->room = s->room * 2 > s->at + n ? s->room * 2 : s->at + n;
    if (s->room > s->most) s->room = s->most;
    s->out = mem_realloc(s->out, s->room + 1);
    return true;
}

/* What the two letters before say about the next one. */
static int context(int mode, u32 a, u32 b)
{
    static const u8 first[128] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        8, 12, 16, 12, 12, 20, 12, 16, 24, 28, 12, 12, 32, 12, 36, 12, 44, 44, 44, 44, 44, 44, 44, 44, 44, 44, 32, 32, 24, 40, 28, 12,
        12, 48, 52, 52, 52, 48, 52, 52, 52, 48, 52, 52, 52, 52, 52, 48, 52, 52, 52, 52, 52, 48, 52, 52, 52, 52, 52, 24, 12, 28, 12, 12,
        12, 56, 60, 60, 60, 56, 60, 60, 60, 56, 60, 60, 60, 60, 60, 56, 60, 60, 60, 60, 60, 56, 60, 60, 60, 60, 60, 24, 12, 28, 12, 0,
    };
#define SIGNED(v) ((v) == 0 ? 0 : (v) < 16 ? 1 : (v) < 64 ? 2 : (v) < 128 ? 3 : (v) < 192 ? 4 : (v) < 240 ? 5 : (v) < 255 ? 6 : 7)
    if (mode == 0) return (int)(a & 63);
    if (mode == 1) return (int)(a >> 2);
    if (mode == 3) return SIGNED(a) << 3 | SIGNED(b);
    int x = a < 128 ? first[a] : (int)(a >= 192) * 2 + (int)(a & 1);
    int y = b <= 32 || b == 127 ? 0 : b >= 224 ? 2 : b >= 128 ? 0 : b >= 'a' && b <= 'z' ? 3 : (b >= '0' && b <= '9') || (b >= 'A' && b <= 'Z') ? 2 : 1;
    return x | y;
}

typedef struct { u32 ring[4]; int at; size_t window; const u8 *words; } Past;

typedef struct { Kind k[3]; u8 mode[256], *maps[2]; Prefix *codes[3]; int n[3]; } Head;

static void head_free(Head *h)
{
    for (int i = 0; i < 3; i++) {
        prefix_free(&h->k[i].which);
        prefix_free(&h->k[i].length);
        for (int c = 0; h->codes[i] && c < h->n[i]; c++) prefix_free(&h->codes[i][c]);
        mem_free(h->codes[i]);
    }
    mem_free(h->maps[0]);
    mem_free(h->maps[1]);
}

static bool packed(In *s, Past *past, Head *h, size_t len)
{
    for (int i = 0; i < 3; i++) if (!kind_read(s, &h->k[i])) return false;
    int post = (int)bits(s, 2), direct = (int)bits(s, 4) << post;
    for (int i = 0; i < h->k[0].types; i++) h->mode[i] = (u8)bits(s, 2);
    if (!(h->maps[0] = map_read(s, h->k[0].types * 64, &h->n[0])) || !(h->maps[1] = map_read(s, h->k[2].types * 4, &h->n[2]))) return false;
    h->n[1] = h->k[1].types;
    int size[3] = { 256, 704, 16 + direct + (48 << post) };
    for (int i = 0; i < 3; i++) {
        h->codes[i] = mem_alloc((size_t)h->n[i] * sizeof(Prefix));
        for (int c = 0; c < h->n[i]; c++) if (!prefix_read(&s->b, &h->codes[i][c], size[i])) return false;
    }
    static const u8 cell[11][2] = { { 0, 0 }, { 0, 8 }, { 0, 0 }, { 0, 8 }, { 8, 0 }, { 8, 8 }, { 0, 16 }, { 16, 0 }, { 8, 16 }, { 16, 8 }, { 16, 16 } };
    static const u16 ins[24] = { 0, 1, 2, 3, 4, 5, 6, 8, 10, 14, 18, 26, 34, 50, 66, 98, 130, 194, 322, 578, 1090, 2114, 6210, 22594 };
    static const u8 ins_more[24] = { 0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 7, 8, 9, 10, 12, 14, 24 };
    static const u16 cop[24] = { 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14, 18, 22, 30, 38, 54, 70, 102, 134, 198, 326, 582, 1094, 2118 };
    static const u8 cop_more[24] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 7, 8, 9, 10, 24 };
    static const u8 word_bits[25] = { 0, 0, 0, 0, 10, 10, 11, 11, 10, 10, 10, 10, 10, 9, 9, 8, 7, 7, 8, 7, 7, 6, 6, 5, 5 };
    size_t end = s->at + len;
    while (s->at < end && !s->b.over) {
        step(s, &h->k[1]);
        int c = symbol(s, &h->codes[1][h->k[1].type]);
        int i = cell[c >> 6][0] + (c >> 3 & 7), k = cell[c >> 6][1] + (c & 7);
        size_t put = ins[i] + bits(s, ins_more[i]), copy = cop[k] + bits(s, cop_more[k]);
        if (s->b.over || put > end - s->at) return false;
        for (; put; put--) {
            step(s, &h->k[0]);
            u32 a = s->at > 0 ? s->out[s->at - 1] : 0, b = s->at > 1 ? s->out[s->at - 2] : 0;
            int t = h->k[0].type, tree = h->maps[0][t * 64 + context(h->mode[t], a, b)];
            if (tree >= h->n[0]) return false;
            s->out[s->at++] = (u8)symbol(s, &h->codes[0][tree]);
        }
        if (s->at >= end) break;
        size_t far_ = s->at < past->window ? s->at : past->window, dist;
        int code = 0;
        if (c >= 128) {
            step(s, &h->k[2]);
            int tree = h->maps[1][h->k[2].type * 4 + (copy > 4 ? 3 : (int)copy - 2)];
            if (tree >= h->n[2]) return false;
            code = symbol(s, &h->codes[2][tree]);
        }
        if (code < 16) {
            static const signed char which[16] = { 0, 1, 2, 3, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1 }, more[16] = { 0, 0, 0, 0, -1, 1, -2, 2, -3, 3, -1, 1, -2, 2, -3, 3 };
            i64 d = (i64)past->ring[(past->at + 3 - which[code]) & 3] + more[code];
            if (d <= 0) return false;
            dist = (size_t)d;
        } else if (code < 16 + direct) dist = (size_t)(code - 15);
        else {
            int v = code - direct - 16, high = v >> post, n = 1 + (v >> (post + 1));
            dist = ((((size_t)(2 + (high & 1)) << n) - 4 + bits(s, n)) << post) + (size_t)(v & ((1 << post) - 1)) + (size_t)direct + 1;
        }
        if (dist > far_) {                  /* before the beginning: a word */
            if (copy < 4 || copy > 24) return false;
            size_t id = dist - far_ - 1, all = (size_t)1 << word_bits[copy], from = 0;
            u8 w[80];
            if (id >> word_bits[copy] >= 121) return false;
            for (size_t l = 4; l < copy; l++) from += l << word_bits[l];
            int n = word(w, past->words + from + (id & (all - 1)) * copy, (int)copy, (int)(id >> word_bits[copy]));
            if ((size_t)n > end - s->at) return false;
            memcpy(s->out + s->at, w, (size_t)n);
            s->at += (size_t)n;
            continue;
        }
        if (code) { past->ring[past->at & 3] = (u32)dist; past->at++; }
        if (copy > end - s->at) return false;
        u8 *o = s->out + s->at;
        for (size_t q = 0; q < copy; q++) o[q] = o[(ptrdiff_t)q - (ptrdiff_t)dist];
        s->at += copy;
    }
    return !s->b.over;
}

u8 *brotli_read(const void *data, size_t size, size_t most, const u8 *words, size_t *n)
{
    In s = { .b = { .p = data, .end = (const u8 *)data + size }, .most = most };
    Past past = { .ring = { 16, 15, 11, 4 }, .words = words };
    int w = 16;
    if (bits(&s, 1)) {
        w = 17 + (int)bits(&s, 3);
        if (w == 17) { w = (int)bits(&s, 3); w = w ? w + 8 : 17; if (w == 9) return NULL; }
    }
    past.window = ((size_t)1 << w) - 16;
    s.out = mem_alloc(1);
    bool ok = true, last = false;
    while (ok && !last) {
        last = bits(&s, 1);
        if (last && bits(&s, 1)) break;
        int nibbles = (int)bits(&s, 2) + 4;
        size_t len = 0;
        if (nibbles == 7) {                 /* a note for somebody else */
            int b;
            if (last || bits(&s, 1)) { ok = false; break; }
            b = (int)bits(&s, 2);
            for (int i = 0; i < b; i++) len |= (size_t)bits(&s, 8) << i * 8;
            len += b > 0;
            bits(&s, s.b.n & 7);
            for (; len && s.b.n >= 8; len--) bits(&s, 8);
            if (len > (size_t)(s.b.end - s.b.p)) { ok = false; break; }
            s.b.p += len;
            continue;
        }
        for (int i = 0; i < nibbles; i++) len |= (size_t)bits(&s, 4) << i * 4;
        len++;
        if (s.b.over || !room(&s, len)) { ok = false; break; }
        if (!last && bits(&s, 1)) {
            bits(&s, s.b.n & 7);
            for (; len && s.b.n >= 8; len--) s.out[s.at++] = (u8)bits(&s, 8);
            if (len > (size_t)(s.b.end - s.b.p)) { ok = false; break; }
            memcpy(s.out + s.at, s.b.p, len);
            s.b.p += len;
            s.at += len;
            continue;
        }
        Head *h = mem_alloc(sizeof *h);
        ok = packed(&s, &past, h, len);
        head_free(h);
        mem_free(h);
    }
    if (!ok || s.b.over) { mem_free(s.out); return NULL; }
    s.out[s.at] = 0;
    *n = s.at;
    return s.out;
}
