#include "core/deflate.h"

#define WINDOW 32768
#define HASH 15
#define TRIES 48                /* how many earlier places are looked at for each match */
#define BLOCK 32768             /* symbols that share one pair of codes */

static const u16 len_base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const u8 len_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const u16 dist_base[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const u8 dist_extra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
static const u8 code_order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };

/* ---- writing ---- */

typedef struct { StrBuf *out; u64 bits; int n; } Bits;

static void put(Bits *b, u32 v, int n)
{
    b->bits |= (u64)v << b->n;
    b->n += n;
    if (b->n < 32) return;
    u32 w = (u32)b->bits;
    sb_add(b->out, (const char *)&w, 4);
    b->bits >>= 32;
    b->n -= 32;
}

static void to_byte(Bits *b)
{
    while (b->n > 0) {
        char c = (char)b->bits;
        sb_add(b->out, &c, 1);
        b->bits >>= 8;
        b->n -= 8;
    }
    b->n = 0;
    b->bits = 0;
}

typedef struct { u32 count; int at; } Leaf;
static int by_count(const void *a, const void *b)
{
    const Leaf *x = a, *y = b;
    return x->count != y->count ? (x->count < y->count ? -1 : 1) : x->at - y->at;
}

/* Huffman lengths of at most `most` bits, by the in-place method of Moffat and
   Katajainen; codes that come out too long are shortened keeping the sum. */
static void lengths(const u32 *count, int n, int most, u8 *len)
{
    Leaf leaf[288];
    u32 a[288];
    int m = 0, per[33] = { 0 };
    memset(len, 0, (size_t)n);
    for (int i = 0; i < n; i++) if (count[i]) leaf[m++] = (Leaf){ count[i], i };
    if (!m) { len[0] = 1; return; }
    if (m == 1) { len[leaf[0].at] = 1; return; }
    qsort(leaf, (size_t)m, sizeof *leaf, by_count);
    for (int i = 0; i < m; i++) a[i] = leaf[i].count;
    a[0] += a[1];
    int root = 0, next = 2;
    for (int i = 1; i < m - 1; i++) {
        if (next >= m || a[root] < a[next]) { a[i] = a[root]; a[root++] = (u32)i; } else a[i] = a[next++];
        if (next >= m || (root < i && a[root] < a[next])) { a[i] += a[root]; a[root++] = (u32)i; } else a[i] += a[next++];
    }
    a[m - 2] = 0;
    for (int i = m - 3; i >= 0; i--) a[i] = a[a[i]] + 1;
    int avail = 1, used = 0, depth = 0, at = m - 1;
    root = m - 2;
    while (avail > 0) {
        while (root >= 0 && (int)a[root] == depth) { used++; root--; }
        while (avail > used) { a[at--] = (u32)depth; avail--; }
        avail = 2 * used;
        depth++;
        used = 0;
    }
    for (int i = 0; i < m; i++) per[imin((int)a[i], most)]++;
    u32 total = 0;
    for (int i = 1; i <= most; i++) total += (u32)per[i] << (most - i);
    while (total > 1u << most) {
        int i = most - 1;
        per[most]--;
        while (!per[i]) i--;
        per[i]--;
        per[i + 1] += 2;
        total--;
    }
    int k = m;
    for (int i = 1; i <= most; i++) for (int j = 0; j < per[i]; j++) len[leaf[--k].at] = (u8)i;
}

static void codes(const u8 *len, int n, u16 *code)
{
    int per[16] = { 0 }, next[16] = { 0 };
    for (int i = 0; i < n; i++) per[len[i]]++;
    per[0] = 0;
    for (int i = 1; i < 16; i++) next[i] = (next[i - 1] + per[i - 1]) << 1;
    for (int i = 0; i < n; i++) {
        int c = next[len[i]]++, r = 0;
        for (int b = 0; b < len[i]; b++) r = r << 1 | (c >> b & 1);
        code[i] = (u16)r;
    }
}

typedef struct { u16 len, dist; } Sym;      /* dist 0: a byte */

static int len_code(int len)
{
    int c = 28;
    while (len < len_base[c]) c--;
    return c;
}

static int dist_code(int dist)
{
    int c = 29;
    while (dist < dist_base[c]) c--;
    return c;
}

static void block(Bits *b, const Sym *s, int n)
{
    static const u8 rep_bits[3] = { 2, 3, 7 };
    u32 lit[286] = { 0 }, dst[30] = { 0 }, clc[19] = { 0 };
    u8 ll[286], dl[30], cl[19], all[316], run[316], extra[316];
    u16 lc[286], dc[30], cc[19];
    u8 lens[259];
    for (int i = 3; i < 259; i++) lens[i] = (u8)len_code(i);
    for (int i = 0; i < n; i++)
        if (s[i].dist) { lit[257 + lens[s[i].len]]++; dst[dist_code(s[i].dist)]++; } else lit[s[i].len]++;
    lit[256] = 1;
    lengths(lit, 286, 15, ll);
    lengths(dst, 30, 15, dl);
    codes(ll, 286, lc);
    codes(dl, 30, dc);
    int nl = 286, nd = 30, na, nr = 0;
    while (nl > 257 && !ll[nl - 1]) nl--;
    while (nd > 1 && !dl[nd - 1]) nd--;
    memcpy(all, ll, (size_t)nl);
    memcpy(all + nl, dl, (size_t)nd);
    na = nl + nd;
    for (int i = 0; i < na;) {
        int k = 1;
        while (i + k < na && all[i + k] == all[i]) k++;
        if (!all[i] && k >= 3) {
            k = imin(k, 138);
            run[nr] = k > 10 ? 18 : 17;
            extra[nr++] = (u8)(k > 10 ? k - 11 : k - 3);
            i += k;
        } else {
            run[nr] = all[i];
            extra[nr++] = 0;
            i++;
            if (k - 1 >= 3) {
                k = imin(k - 1, 6);
                run[nr] = 16;
                extra[nr++] = (u8)(k - 3);
                i += k;
            }
        }
    }
    for (int i = 0; i < nr; i++) clc[run[i]]++;
    lengths(clc, 19, 7, cl);
    codes(cl, 19, cc);
    int nc = 19;
    while (nc > 4 && !cl[code_order[nc - 1]]) nc--;
    put(b, 2u << 1, 3);         /* not the last, with codes of its own */
    put(b, (u32)nl - 257, 5);
    put(b, (u32)nd - 1, 5);
    put(b, (u32)nc - 4, 4);
    for (int i = 0; i < nc; i++) put(b, cl[code_order[i]], 3);
    for (int i = 0; i < nr; i++) {
        put(b, cc[run[i]], cl[run[i]]);
        if (run[i] >= 16) put(b, extra[i], rep_bits[run[i] - 16]);
    }
    for (int i = 0; i < n; i++) {
        if (!s[i].dist) { put(b, lc[s[i].len], ll[s[i].len]); continue; }
        int l = lens[s[i].len], d = dist_code(s[i].dist);
        put(b, lc[257 + l], ll[257 + l]);
        put(b, (u32)s[i].len - len_base[l], len_extra[l]);
        put(b, dc[d], dl[d]);
        put(b, (u32)s[i].dist - dist_base[d], dist_extra[d]);
    }
    put(b, lc[256], ll[256]);
}

static u32 hash3(const u8 *p) { return ((u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16) * 0x9E3779B1u >> (32 - HASH); }

void deflate_piece(StrBuf *out, const void *data, size_t n, bool last)
{
    const u8 *p = data;
    Bits b = { out, 0, 0 };
    i32 *head = mem_alloc(((size_t)1 << HASH) * sizeof *head), *prev = mem_alloc(WINDOW * sizeof *prev);
    Sym *sym = mem_alloc(BLOCK * sizeof *sym);
    int ns = 0;
    for (int i = 0; i < 1 << HASH; i++) head[i] = -1;
    for (size_t i = 0; i < n;) {
        int best = 0, dist = 0, room = n - i < 258 ? (int)(n - i) : 258;
        if (room >= 4) {
            i32 at = head[hash3(p + i)];
            for (int t = 0; t < TRIES && at >= 0 && i - (size_t)at <= WINDOW - 1; t++) {
                const u8 *q = p + at;
                if (q[best] == p[i + (size_t)best] && !memcmp(q, p + i, 3)) {
                    int k = 3;
                    while (k < room && q[k] == p[i + (size_t)k]) k++;
                    if (k > best) { best = k; dist = (int)(i - (size_t)at); if (k == room) break; }
                }
                i32 older = prev[at & (WINDOW - 1)];
                if (older >= at) break;
                at = older;
            }
        }
        int step = best >= 4 || (best == 3 && dist < 4096) ? best : 1;
        sym[ns++] = step > 1 ? (Sym){ (u16)step, (u16)dist } : (Sym){ p[i], 0 };
        /* inside long matches, only some places are remembered */
        for (int k = 0; k < step; k += step > 64 ? 4 : 1)
            if (i + (size_t)k + 3 <= n) {
                u32 h = hash3(p + i + k);
                prev[(i + (size_t)k) & (WINDOW - 1)] = head[h];
                head[h] = (i32)(i + (size_t)k);
            }
        i += (size_t)step;
        if (ns == BLOCK) { block(&b, sym, ns); ns = 0; }
    }
    if (ns) block(&b, sym, ns);
    put(&b, last, 1);           /* an empty stored block leaves everything on a byte */
    put(&b, 0, 2);
    to_byte(&b);
    sb_add(out, "\x00\x00\xFF\xFF", 4);
    mem_free(sym);
    mem_free(prev);
    mem_free(head);
}

/* ---- reading ---- */

typedef struct { const u8 *p, *end; u64 bits; int n; bool over; } In;
typedef struct { u16 fast[1024]; u16 count[16], symbol[288]; } Table;      /* fast: symbol << 4 | length */

static u32 need(In *s, int n)
{
    while (s->n < n) {
        if (s->p < s->end) s->bits |= (u64)*s->p++ << s->n;
        else if (s->n + 8 > 56) { s->over = true; return 0; }
        else s->over = s->over || s->n < 0;
        s->n += 8;
    }
    u32 v = (u32)(s->bits & ((1ull << n) - 1));
    return v;
}
static u32 take(In *s, int n) { u32 v = need(s, n); s->bits >>= n; s->n -= n; return v; }

static bool build(Table *t, const u8 *len, int n)
{
    u16 at[16];
    int left = 1;
    memset(t, 0, sizeof *t);
    for (int i = 0; i < n; i++) t->count[len[i]]++;
    t->count[0] = 0;
    for (int i = 1; i < 16; i++) { left = left * 2 - t->count[i]; if (left < 0) return false; }
    at[1] = 0;
    for (int i = 1; i < 15; i++) at[i + 1] = (u16)(at[i] + t->count[i]);
    u16 code[288];
    codes(len, n, code);
    for (int i = 0; i < n; i++) {
        if (!len[i]) continue;
        t->symbol[at[len[i]]++] = (u16)i;
        if (len[i] <= 10) for (int k = code[i]; k < 1024; k += 1 << len[i]) t->fast[k] = (u16)(i << 4 | len[i]);
    }
    return true;
}

static int symbol(In *s, const Table *t)
{
    need(s, 15);
    u16 f = t->fast[s->bits & 1023];
    if (f) { s->bits >>= f & 15; s->n -= f & 15; return f >> 4; }
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)(s->bits >> (l - 1) & 1);
        int c = t->count[l];
        if (code - c < first) { s->bits >>= l; s->n -= l; return t->symbol[index + code - first]; }
        index += c;
        first = (first + c) << 1;
        code <<= 1;
    }
    return -1;
}

static bool inflate(void *to, size_t n, const void *data, size_t size, size_t *got)
{
    In s = { data, (const u8 *)data + size, 0, 0, false };
    u8 *out = to;
    size_t at = 0;
    Table *lt = mem_alloc(sizeof *lt), *dt = mem_alloc(sizeof *dt);
    bool ok = false, last = false;
    while (!last) {
        last = take(&s, 1);
        u32 kind = take(&s, 2);
        if (s.over || kind == 3) goto end;
        if (kind == 0) {
            take(&s, s.n & 7);
            u32 len = take(&s, 16), inv = take(&s, 16);
            if ((len ^ inv) != 0xFFFF || len > n - at) goto end;
            while (len && s.n >= 8) { out[at++] = (u8)take(&s, 8); len--; }
            if ((size_t)(s.end - s.p) < len) goto end;
            memcpy(out + at, s.p, len);
            s.p += len;
            at += len;
            continue;
        }
        u8 len[320] = { 0 };
        int nl = 288, nd = 30;
        if (kind == 1) {
            for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            for (int i = 0; i < 30; i++) len[288 + i] = 5;
        } else {
            u8 cl[19] = { 0 };
            nl = (int)take(&s, 5) + 257;
            nd = (int)take(&s, 5) + 1;
            int nc = (int)take(&s, 4) + 4;
            for (int i = 0; i < nc; i++) cl[code_order[i]] = (u8)take(&s, 3);
            if (nl > 286 || nd > 30 || !build(lt, cl, 19)) goto end;
            for (int i = 0; i < nl + nd;) {
                int c = symbol(&s, lt), rep, v = 0;
                if (c < 0 || s.over) goto end;
                if (c < 16) { len[i++] = (u8)c; continue; }
                if (c == 16) { if (!i) goto end; v = len[i - 1]; rep = 3 + (int)take(&s, 2); }
                else rep = c == 17 ? 3 + (int)take(&s, 3) : 11 + (int)take(&s, 7);
                if (i + rep > nl + nd) goto end;
                while (rep--) len[i++] = (u8)v;
            }
        }
        if (!build(lt, len, nl) || !build(dt, len + nl, nd)) goto end;
        for (;;) {
            int c = symbol(&s, lt);
            if (c < 0 || s.over) goto end;
            if (c < 256) { if (at == n) goto end; out[at++] = (u8)c; continue; }
            if (c == 256) break;
            if ((c -= 257) > 28) goto end;
            size_t l = len_base[c] + take(&s, len_extra[c]);
            int d = symbol(&s, dt);
            if (d < 0 || d > 29) goto end;
            size_t dist = dist_base[d] + take(&s, dist_extra[d]);
            if (dist > at || l > n - at) goto end;
            const u8 *q = out + at - dist;
            for (size_t i = 0; i < l; i++) out[at + i] = q[i];
            at += l;
        }
    }
    ok = at == n && !s.over;
end:
    mem_free(lt);
    mem_free(dt);
    *got = at;
    return ok;
}

bool inflate_exact(void *out, size_t n, const void *data, size_t size) { size_t got; return inflate(out, n, data, size, &got); }

size_t inflate_some(void *out, size_t n, const void *data, size_t size)
{
    size_t got;
    inflate(out, n, data, size, &got);
    return got;
}

/* ---- checks ---- */

u32 crc32_add(u32 crc, const void *data, size_t n)
{
    static u32 table[256];
    static volatile bool ready;
    if (!ready) {
        for (u32 i = 0; i < 256; i++) {
            u32 c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xEDB88320u : c >> 1;
            table[i] = c;       /* the same from any thread */
        }
        ready = true;
    }
    const u8 *p = data;
    crc = ~crc;
    while (n--) crc = table[(crc ^ *p++) & 255] ^ crc >> 8;
    return ~crc;
}

u32 adler32(const void *data, size_t n)
{
    const u8 *p = data;
    u32 a = 1, b = 0;
    while (n) {
        size_t k = n < 5552 ? n : 5552;
        n -= k;
        while (k--) { a += *p++; b += a; }
        a %= 65521;
        b %= 65521;
    }
    return b << 16 | a;
}

u32 adler32_join(u32 x, u32 y, size_t n)
{
    const u32 m = 65521;
    u32 rem = (u32)(n % m), a = x & 0xFFFF, b = (u32)((u64)rem * a % m);
    a = (a + (y & 0xFFFF) + m - 1) % m;
    b = (b + (x >> 16) + (y >> 16) + m - rem) % m;
    return b << 16 | a;
}
