#include "files/jxl/modular.h"

/* ---- the tree ---- */

void guide_tree_free(Tree *t) { mem_free(t->v); codes_free(&t->codes); memset(t, 0, sizeof *t); }

bool guide_tree_read(Bits *b, Tree *t)
{
    Codes c;
    Reader r;
    memset(t, 0, sizeof *t);
    if (!codes_read(b, 6, &c)) { codes_free(&c); return false; }
    reader_start(&r, &c, b, 0);
    int cap = 0, leaves = 0;
    bool ok = true;
    for (int left = 1; left > 0 && ok;) {
        if (t->n + left > 1 << 22) { ok = false; break; }
        if (t->n == cap) { cap = cap ? cap * 2 : 64; t->v = mem_realloc(t->v, (size_t)cap * sizeof *t->v); }
        left--;
        Node k = { .about = (int)reader_get(&r, 1) - 1 };
        if (k.about < 0) {
            k.guess = (int)reader_get(&r, 2);
            k.plus = signed_of(reader_get(&r, 3));
            u32 log = reader_get(&r, 4), m = reader_get(&r, 5);
            k.times = log < 31 ? (m + 1) << log : 0;
            k.context = leaves++;
            ok = k.guess < 14 && log < 31 && m < (1u << (31 - log)) - 1;
        } else {
            k.than = signed_of(reader_get(&r, 0));
            k.more = t->n + left + 1;
            k.less = k.more + 1;
            left += 2;
            ok = k.about < 4096;
        }
        t->v[t->n++] = k;
        ok = ok && !b->over;
    }
    reader_end(&r);
    codes_free(&c);
    return ok && codes_read(b, leaves, &t->codes);
}

/* ---- the guess that learns ---- */

typedef struct { int p1, p2, p3[5]; u32 w[4]; } Habits;
typedef struct { const Habits *h; int w; i32 *miss; u32 *sum[4]; i64 each[4]; i64 last; } Learner;
static u32 inverse[64];

static Habits habits_read(Bits *b)
{
    Habits h = { 16, 10, { 7, 7, 7, 0, 0 }, { 13, 12, 12, 12 } };
    if (bits_get(b, 1)) return h;
    h.p1 = (int)bits_get(b, 5);
    h.p2 = (int)bits_get(b, 5);
    for (int i = 0; i < 5; i++) h.p3[i] = (int)bits_get(b, 5);
    for (int i = 0; i < 4; i++) h.w[i] = bits_get(b, 4);
    return h;
}

/* Returns the guess; *most: the biggest of the last mistakes, with its sign. */
static i64 learner_guess(Learner *l, int x, int y, i64 n, i64 w, i64 ne, i64 nw, i64 nn, i32 *most)
{
    const Habits *h = l->h;
    int row = l->w + 2, now = y & 1 ? 0 : row, up = (y & 1 ? row : 0) + x, un = x < l->w - 1 ? up + 1 : up, uw = x > 0 ? up - 1 : up;
    u32 k[4], all = 0;
    for (int i = 0; i < 4; i++) {
        u32 s = l->sum[i][up] + l->sum[i][un] + l->sum[i][uw];
        int shift = imax(0, log2_down(s + 1 ? s + 1 : ~0u) - 5);
        k[i] = 4 + ((h->w[i] * inverse[s >> shift & 63]) >> shift);
        all += k[i];
    }
    n *= 8; w *= 8; ne *= 8; nw *= 8; nn *= 8;
    i64 mw = x ? l->miss[now + x - 1] : 0, mn = l->miss[up], mnw = l->miss[uw], mne = l->miss[un], big = mw;
    if (llabs(mn) > llabs(big)) big = mn;
    if (llabs(mnw) > llabs(big)) big = mnw;
    if (llabs(mne) > llabs(big)) big = mne;
    *most = (i32)big;
    l->each[0] = w + ne - n;
    l->each[1] = n - (((mn + mw + mne) * h->p1) >> 5);
    l->each[2] = w - (((mn + mw + mnw) * h->p2) >> 5);
    l->each[3] = n - ((mnw * h->p3[0] + mn * h->p3[1] + mne * h->p3[2] + (nn - n) * h->p3[3] + (nw - w) * h->p3[4]) >> 5);
    int log = log2_down(all) - 4;
    all = 0;
    for (int i = 0; i < 4; i++) all += k[i] >>= log;
    i64 s = (all >> 1) - 1;
    for (int i = 0; i < 4; i++) s += l->each[i] * k[i];
    l->last = (s * inverse[(all - 1) & 63]) >> 24;
    if (((mn ^ mw) | (mn ^ mnw)) <= 0) {
        i64 hi = w > ne ? w : ne, lo = w < ne ? w : ne;
        if (n > hi) hi = n;
        if (n < lo) lo = n;
        if (l->last > hi) l->last = hi;
        if (l->last < lo) l->last = lo;
    }
    return (l->last + 3) >> 3;
}

static void learner_see(Learner *l, int x, int y, i64 v)
{
    int row = l->w + 2, now = (y & 1 ? 0 : row) + x, up = (y & 1 ? row : 0) + x;
    v *= 8;
    l->miss[now] = (i32)(l->last - v);
    for (int i = 0; i < 4; i++) {
        u32 e = (u32)((llabs(l->each[i] - v) + 3) >> 3);
        l->sum[i][now] = e;
        l->sum[i][up + 1] += e;
    }
}

static void learner_open(Learner *l, const Habits *h, int w)
{
    *l = (Learner){ .h = h, .w = w };
    size_t row = (size_t)(w + 2) * 2;
    l->miss = mem_alloc(row * 5 * 4);
    for (int i = 0; i < 4; i++) l->sum[i] = (u32 *)l->miss + row * (size_t)(i + 1);
}

/* ---- pixels ---- */

typedef struct { i64 n, w, nw, ne, ww, nn, nee; } Around;

static inline Around around(const i32 *p, int w, int x, int y)
{
    Around a;
    const i32 *up = p - w;
    a.w = x ? p[x - 1] : y ? up[x] : 0;
    a.n = y ? up[x] : a.w;
    a.nw = x && y ? up[x - 1] : a.w;
    a.ne = y && x + 1 < w ? up[x + 1] : a.n;
    a.ww = x > 1 ? p[x - 2] : a.w;
    a.nn = y > 1 ? up[x - w] : a.n;
    a.nee = y && x + 2 < w ? up[x + 2] : a.ne;
    return a;
}

static inline i64 slope(i64 n, i64 w, i64 nw)
{
    i64 lo = n < w ? n : w, hi = n < w ? w : n, g = n + w - nw;
    return g < lo ? lo : g > hi ? hi : g;
}

static inline i64 guess(int how, const Around *a, i64 learnt)
{
    switch (how) {
    case 1: return a->w;
    case 2: return a->n;
    case 3: return (a->w + a->n) / 2;
    case 4: { i64 p = a->w + a->n - a->nw; return llabs(p - a->w) < llabs(p - a->n) ? a->w : a->n; }
    case 5: return slope(a->n, a->w, a->nw);
    case 6: return learnt;
    case 7: return a->ne;
    case 8: return a->nw;
    case 9: return a->ww;
    case 10: return (a->w + a->nw) / 2;
    case 11: return (a->nw + a->n) / 2;
    case 12: return (a->n + a->ne) / 2;
    case 13: return (6 * a->n - 2 * a->nn + 7 * a->w + a->ww + a->nee + 3 * a->ne + 8) / 16;
    }
    return 0;
}

/* Of the tree, only what may be asked in this channel. */
static Node *prune(const Tree *t, int channel, int id, int *n)
{
    Node *v = NULL;
    int cap = 0;
#define FOLLOW(k) while (t->v[k].about == 0 || t->v[k].about == 1) k = (t->v[k].about ? id : channel) > t->v[k].than ? t->v[k].more : t->v[k].less
#define PUT(k) do { int q = (k); FOLLOW(q); if (*n == cap) { cap = cap ? cap * 2 : 32; v = mem_realloc(v, (size_t)cap * sizeof *v); } v[(*n)++] = t->v[q]; } while (0)
    *n = 0;
    PUT(0);
    for (int i = 0; i < *n; i++) {
        if (v[i].about < 0) continue;
        int more = v[i].more, less = v[i].less;
        v[i].more = *n;
        PUT(more);
        v[i].less = *n;
        PUT(less);
    }
    return v;
}

static bool channel_read(const Planes *p, int c, int id, const Tree *t, const Habits *h, Reader *r)
{
    const Channel *ch = &p->v[c];
    int n, w = ch->w, refs[16], nr = 0, most = 0;
    bool learns = false;
    Node *v = prune(t, c, id, &n);
    for (int i = 0; i < n; i++) { learns |= v[i].about == 15 || (v[i].about < 0 && v[i].guess == 6); most = imax(most, v[i].about); }
    for (int k = c - 1; k >= 0 && nr < COUNT(refs) && most >= 16 + nr * 4; k--) {
        const Channel *q = &p->v[k];
        if (q->w == ch->w && q->h == ch->h && q->hs == ch->hs && q->vs == ch->vs) refs[nr++] = k;
    }
    Learner l = { 0 };
    if (learns) learner_open(&l, h, w);
    for (int y = 0; y < ch->h && !r->b->over; y++) {
        i32 *o = ch->px + (size_t)y * (size_t)w;
        if (n == 1 && !learns) {
            const Node *k = v;
            if (k->guess == 5 && y) {               /* the one that is used the most */
                const i32 *up = o - w;
                for (int x = 0; x < w; x++) {
                    i64 a = x ? o[x - 1] : up[0], d = x ? up[x - 1] : a;
                    o[x] = (i32)(u32)(slope(up[x], a, d) + (i64)signed_of(reader_get(r, k->context)) * k->times + k->plus);
                }
            } else for (int x = 0; x < w; x++) {
                Around a = around(o, w, x, y);
                o[x] = (i32)(u32)(guess(k->guess, &a, 0) + (i64)signed_of(reader_get(r, k->context)) * k->times + k->plus);
            }
            continue;
        }
        i64 plane = 0;
        for (int x = 0; x < w; x++) {
            Around a = around(o, w, x, y);
            i32 miss = 0;
            i64 learnt = learns ? learner_guess(&l, x, y, a.n, a.w, a.ne, a.nw, a.nn, &miss) : 0, before = plane;
            plane = a.w + a.n - a.nw;
            const Node *k = v;
            while (k->about >= 0) {
                i64 q = 0;
                switch (k->about) {
                case 2: q = y; break;
                case 3: q = x; break;
                case 4: q = llabs(a.n); break;
                case 5: q = llabs(a.w); break;
                case 6: q = a.n; break;
                case 7: q = a.w; break;
                case 8: q = a.w - before; break;
                case 9: q = plane; break;
                case 10: q = a.w - a.nw; break;
                case 11: q = a.nw - a.n; break;
                case 12: q = a.n - a.ne; break;
                case 13: q = a.n - a.nn; break;
                case 14: q = a.w - a.ww; break;
                case 15: q = miss; break;
                default: {
                    int m = (k->about - 16) >> 2, what = (k->about - 16) & 3;
                    if (m >= nr) break;
                    const i32 *e = p->v[refs[m]].px + (size_t)y * (size_t)w;
                    q = e[x];
                    if (what > 1) { i64 ew = x ? e[x - 1] : 0, en = y ? e[x - w] : ew; q -= slope(en, ew, x && y ? e[x - w - 1] : ew); }
                    if (!(what & 1)) q = llabs(q);
                }
                }
                k = v + (q > k->than ? k->more : k->less);
            }
            o[x] = (i32)(u32)(guess(k->guess, &a, learnt) + (i64)signed_of(reader_get(r, k->context)) * k->times + k->plus);
            if (learns) learner_see(&l, x, y, o[x]);
        }
    }
    mem_free(l.miss);
    mem_free(v);
    return !r->b->over;
}

/* ---- a list of channels ---- */

static bool channel_new(Channel *c, int w, int h, int hs, int vs)
{
    *c = (Channel){ w, h, hs, vs, NULL };
    return w >= 0 && h >= 0 && (u64)w * (u64)h < 1ull << 31 && (c->px = calloc((size_t)w * (size_t)h + 1, 4)) != NULL;
}

static void put(Planes *p, int at, Channel c)
{
    if (p->n == p->cap) { p->cap = p->cap ? p->cap * 2 : 8; p->v = mem_realloc(p->v, (size_t)p->cap * sizeof *p->v); }
    memmove(p->v + at + 1, p->v + at, (size_t)(p->n - at) * sizeof *p->v);
    p->v[at] = c;
    p->n++;
}

static void take(Planes *p, int at, int n)
{
    for (int i = 0; i < n; i++) free(p->v[at + i].px);
    memmove(p->v + at, p->v + at + n, (size_t)(p->n - at - n) * sizeof *p->v);
    p->n -= n;
}

bool planes_add(Planes *p, int w, int h, int hs, int vs)
{
    Channel c;
    bool ok = channel_new(&c, w, h, hs, vs);
    if (ok) put(p, p->n, c);
    return ok;
}

void planes_free(Planes *p)
{
    for (int i = 0; i < p->n; i++) free(p->v[i].px);
    mem_free(p->v);
    mem_free(p->change);
    memset(p, 0, sizeof *p);
}

/* ---- what was done before writing them ---- */

enum { CH_COLOR, CH_PALETTE, CH_HALVES };

static void halves_default(const Planes *p, Change *c)
{
    int n = p->n - p->meta, m = p->meta, k = 0;
    if (n < 1) return;
    int w = p->v[m].w, h = p->v[m].h;
#define STEP(a, i, f, q) (c->step[k].across = (a), c->step[k].here = (i), c->step[k].first = (f), c->step[k++].count = (q))
    if (n > 2 && p->v[m + 1].w == w && p->v[m + 1].h == h) { STEP(true, false, m + 1, 2); STEP(false, false, m + 1, 2); }
    if (w <= h && h > 8) { STEP(false, true, m, n); h = (h + 1) / 2; }
    while (w > 8 || h > 8) {
        if (w > 8) { STEP(true, true, m, n); w = (w + 1) / 2; }
        if (h > 8) { STEP(false, true, m, n); h = (h + 1) / 2; }
    }
    c->steps = k;
}

static bool change_read(Planes *p, Bits *b, Change *c)
{
#define FIRST() (int)bits_pick(b, 0, 3, 8, 6, 72, 10, 1096, 13)
    memset(c, 0, sizeof *c);
    c->kind = (int)bits_get(b, 2);
    if (c->kind > 2) return false;
    if (c->kind < 2) c->first = FIRST();
    if (c->kind == CH_COLOR) {
        c->how = (int)bits_pick(b, 6, 0, 0, 2, 2, 4, 10, 6);
        if (c->how >= 42 || c->first + 3 > p->n || (c->first < p->meta && c->first + 3 > p->meta)) return false;
        for (int i = 1; i < 3; i++) if (p->v[c->first + i].w != p->v[c->first].w || p->v[c->first + i].h != p->v[c->first].h) return false;
        return !b->over;
    }
    if (c->kind == CH_PALETTE) {
        c->count = (int)bits_pick(b, 1, 0, 3, 0, 4, 0, 1, 13);
        c->colors = (int)bits_pick(b, 0, 8, 256, 10, 1280, 12, 5376, 16);
        c->deltas = (int)bits_pick(b, 0, 0, 1, 8, 257, 10, 1281, 16);
        c->guess = (int)bits_get(b, 4);
        int end = c->first + c->count;
        if (b->over || end > p->n || c->guess > 13 || (c->first < p->meta && end > p->meta)) return false;
        for (int i = c->first + 1; i < end; i++) if (p->v[i].w != p->v[c->first].w || p->v[i].h != p->v[c->first].h) return false;
        Channel pal;
        if (!channel_new(&pal, c->colors, c->count, -1, -1)) return false;
        p->meta += c->first < p->meta ? 2 - c->count : 1;
        take(p, c->first + 1, c->count - 1);
        put(p, 0, pal);
        return true;
    }
    c->steps = (int)bits_pick(b, 0, 0, 1, 4, 9, 6, 41, 8);
    if (c->steps > COUNT(c->step)) return false;
    for (int i = 0; i < c->steps; i++) {
        c->step[i].across = bits_get(b, 1);
        c->step[i].here = bits_get(b, 1);
        c->step[i].first = FIRST();
        c->step[i].count = (int)bits_pick(b, 1, 0, 2, 0, 3, 0, 4, 4);
    }
    if (b->over) return false;
    if (!c->steps) halves_default(p, c);
    for (int i = 0; i < c->steps; i++) {
        int f = c->step[i].first, k = c->step[i].count, at = c->step[i].here ? f + k : p->n;
        if (f + k > p->n || (f < p->meta && (f + k > p->meta || !c->step[i].here)) || p->n > 4096) return false;
        if (f < p->meta) p->meta += k;
        for (int q = 0; q < k; q++) {
            Channel *a = &p->v[f + q], rest;
            if (!a->w || !a->h) return false;
            int w = a->w, h = a->h;
            if (c->step[i].across) { a->w = (w + 1) / 2; if (a->hs >= 0) a->hs++; w -= a->w; } else { a->h = (h + 1) / 2; if (a->vs >= 0) a->vs++; h -= a->h; }
            if (!channel_new(&rest, w, h, a->hs, a->vs)) return false;
            put(p, at + q, rest);
        }
    }
    return true;
}

static void colors_undo(Planes *p, const Change *c)
{
    Channel *v = p->v + c->first;
    int order = c->how / 7, how = c->how % 7;
    size_t n = (size_t)v->w * (size_t)v->h;
    i32 *in_[3] = { v[0].px, v[1].px, v[2].px };
    for (size_t i = 0; how && i < n; i++) {
        u32 x = (u32)in_[0][i], y = (u32)in_[1][i], z = (u32)in_[2][i];
        if (how == 6) {
            u32 t = x - (u32)((i32)z >> 1), g = z + t, b = t - (u32)((i32)y >> 1);
            x = b + y; y = g; z = b;
        } else {
            if (how & 1) z += x;
            if (how >> 1 == 1) y += x;
            if (how >> 1 == 2) y += (u32)((i32)(x + z) >> 1);
        }
        in_[0][i] = (i32)x; in_[1][i] = (i32)y; in_[2][i] = (i32)z;
    }
    v[order % 3].px = in_[0];
    v[(order + 1 + order / 3) % 3].px = in_[1];
    v[(order + 2 - order / 3) % 3].px = in_[2];
}

#include "files/jxl/tables.h"

static i32 palette_color(const Channel *pal, int i, int c, int bits)
{
    if (i < 0) {
        if (c > 2) return 0;
        i = (-(i + 1)) % 143;
        i32 v = jxl_deltas[(i + 1) >> 1][c] * (i & 1 ? 1 : -1);
        return bits > 8 ? v * (1 << (bits - 8)) : v;
    }
    if (i < pal->w) return pal->px[(size_t)c * (size_t)pal->w + (size_t)i];
    if (c > 2) return 0;
    i -= pal->w;
    i64 top = (1LL << bits) - 1;
    if (i < 64) return (i32)((i >> (c * 2)) % 4 * top / 4 + (1LL << imax(0, bits - 3)));
    i -= 64;
    return (i32)((c == 0 ? i : c == 1 ? i / 5 : i / 25) % 5 * top / 4);
}

static bool palette_undo(Planes *p, const Change *c, const Habits *h)
{
    Channel pal = p->v[0];
    int at = c->first + 1, w = p->v[at].w, high = p->v[at].h, bits = iclamp(p->bits, 1, 31);
    bool ok = true;
    for (int i = 1; i < c->count && ok; i++) {
        Channel q;
        if ((ok = channel_new(&q, w, high, p->v[at].hs, p->v[at].vs))) put(p, at + i, q);
    }
    for (int k = c->count - 1; k >= 0 && ok; k--) {         /* the first one last: it has the places */
        const i32 *from = p->v[at].px;
        i32 *o = p->v[at + k].px, *copy = NULL;
        size_t n = (size_t)w * (size_t)high;
        if (!c->deltas && !c->guess) { for (size_t i = 0; i < n; i++) o[i] = palette_color(&pal, from[i], k, bits); continue; }
        if (!k) {
            if (!(copy = malloc(n * 4 + 4))) { ok = false; break; }
            memcpy(copy, from, n * 4);
            from = copy;
        }
        Learner l = { 0 };
        if (c->guess == 6) learner_open(&l, h, w);
        for (int y = 0; y < high; y++) for (int x = 0; x < w; x++) {
            i32 *r = o + (size_t)y * (size_t)w, miss;
            int i = from[(size_t)y * (size_t)w + (size_t)x];
            Around a = around(r, w, x, y);
            i64 learnt = l.miss ? learner_guess(&l, x, y, a.n, a.w, a.ne, a.nw, a.nn, &miss) : 0;
            i64 v = palette_color(&pal, i, k, bits);
            if (i < c->deltas) v += guess(c->guess, &a, learnt);
            r[x] = (i32)(u32)v;
            if (l.miss) learner_see(&l, x, y, r[x]);
        }
        mem_free(l.miss);
        free(copy);
    }
    if (!ok) return false;
    p->meta += c->first < p->meta - 1 ? c->count - 2 : -1;
    take(p, 0, 1);
    return true;
}

static i64 tendency(i64 b, i64 a, i64 n)
{
    i64 d = 0;
    if (b >= a && a >= n) {
        d = (4 * b - 3 * n - a + 6) / 12;
        if (d - (d & 1) > 2 * (b - a)) d = 2 * (b - a) + 1;
        if (d + (d & 1) > 2 * (a - n)) d = 2 * (a - n);
    } else if (b <= a && a <= n) {
        d = (4 * b - 3 * n - a - 6) / 12;
        if (d + (d & 1) < 2 * (b - a)) d = 2 * (b - a) - 1;
        if (d - (d & 1) < 2 * (a - n)) d = 2 * (a - n);
    }
    return d;
}

static bool halves_undo(Channel *a, const Channel *r, bool across)
{
    Channel o;
    int w = across ? a->w + r->w : a->w, h = across ? a->h : a->h + r->h;
    if (!channel_new(&o, w, h, a->hs - (across && a->hs > 0), a->vs - (!across && a->vs > 0))) return false;
    /* s: from one to the next in the way it was halved; l: from line to line */
    size_t s = across ? 1 : (size_t)w, la = across ? (size_t)a->w : 1, lr = across ? (size_t)r->w : 1, lo = across ? (size_t)w : 1;
    int lines = across ? h : w, na = across ? a->w : a->h, nr = across ? r->w : r->h;
    for (int step = 0; step < (across ? lines : 1); step++)
        for (int i = 0; i < na; i++)
            for (int k = across ? step : 0; k < (across ? step + 1 : lines); k++) {
                const i32 *pa = a->px + (size_t)k * la + (size_t)i * s;
                i32 *q = o.px + (size_t)k * lo + (size_t)i * 2 * s;
                if (i >= nr) { if (i * 2 < na + nr) *q = *pa; continue; }
                i64 v = *pa, next = i + 1 < na ? pa[s] : v, prev = i ? q[-(ptrdiff_t)s] : v;
                i64 d = r->px[(size_t)k * lr + (size_t)i * s] + tendency(prev, v, next), f = v + d / 2;
                q[0] = (i32)(u32)f;
                q[s] = (i32)(u32)(f - d);
            }
    free(a->px);
    *a = o;
    return true;
}

bool planes_undo(Planes *p)
{
    static const Habits usual = { 16, 10, { 7, 7, 7, 0, 0 }, { 13, 12, 12, 12 } };
    bool ok = true;
    while (p->changes && ok) {
        Change *c = &p->change[--p->changes];
        if (c->kind == CH_COLOR) colors_undo(p, c);
        else if (c->kind == CH_PALETTE) {
            Habits h = usual;
            if (c->steps) { h.p1 = c->step[0].first; h.p2 = c->step[0].count; for (int i = 0; i < 5; i++) h.p3[i] = c->step[1 + i].first; for (int i = 0; i < 4; i++) h.w[i] = (u32)c->step[1 + i].count; }
            ok = palette_undo(p, c, &h);
        } else for (int i = c->steps - 1; i >= 0 && ok; i--) {
            int f = c->step[i].first, k = c->step[i].count, at = c->step[i].here ? f + k : p->n - k;
            for (int q = 0; q < k && ok; q++) ok = halves_undo(&p->v[f + q], &p->v[at + q], c->step[i].across);
            if (ok) { if (f < p->meta) p->meta -= k; take(p, at, k); }
        }
    }
    return ok;
}

bool planes_read(Planes *p, Bits *b, const Tree *whole, int id, int most)
{
    if (!p->n) return true;
    for (int i = 0; !inverse[63] && i < 64; i++) inverse[i] = (1u << 24) / (u32)(i + 1);
    bool shared = bits_get(b, 1);
    Habits h = habits_read(b);
    int n = (int)bits_pick(b, 0, 0, 1, 0, 2, 4, 18, 8);
    p->change = mem_alloc((size_t)(n + 1) * sizeof *p->change);
    for (int i = 0; i < n; i++) {
        Change *c = &p->change[i];
        if (!change_read(p, b, c)) return false;
        if (c->kind == CH_PALETTE && c->guess == 6) {       /* it will need to learn in the same way */
            c->steps = 1;
            c->step[0].first = h.p1;
            c->step[0].count = h.p2;
            for (int k = 0; k < 5; k++) c->step[1 + k].first = h.p3[k];
            for (int k = 0; k < 4; k++) c->step[1 + k].count = (int)h.w[k];
        }
        p->changes++;
    }
    Tree own = { 0 };
    bool ok = !b->over && (shared ? whole && whole->n : guide_tree_read(b, &own));
    const Tree *t = shared ? whole : &own;
    int row = 0, end = 0;
    for (; end < p->n; end++) {
        const Channel *c = &p->v[end];
        if (end >= p->meta && (c->w > most || c->h > most)) break;
        if (c->w && c->h) row = imax(row, c->w);
    }
    if (ok) {
        Reader r;
        reader_start(&r, &t->codes, b, row);
        for (int i = 0; i < end && ok; i++) if (p->v[i].w && p->v[i].h) ok = channel_read(p, i, id, t, &h, &r);
        reader_end(&r);
    }
    guide_tree_free(&own);
    return ok;
}
