#include "files/ink_file.h"
#include "doc/pieces.h"

#define MOST_TILES 8192

/* ---- writing ---- */

static void put(StrBuf *b, const void *v, size_t n) { sb_add(b, v, n); }
static void put_int(StrBuf *b, i32 v) { put(b, &v, sizeof v); }
static void put_byte(StrBuf *b, int v) { u8 c = (u8)v; put(b, &c, 1); }

static void put_nib(StrBuf *b, const Nib *n)
{
    StrBuf d = { 0 };
    if (n->form) form_write(n->form, &d);
    put_int(b, (i32)d.n);
    put(b, d.s, d.n);
    sb_free(&d);
    put(b, &n->x0, sizeof n->x0);
    put(b, &n->y0, sizeof n->y0);
    put(b, &n->cell, sizeof n->cell);
    put_int(b, n->w);
    put_int(b, n->h);
    put(b, n->at, (size_t)n->w * (size_t)n->h);
}

static void put_sway(StrBuf *b, const Sway *s)
{
    for (int i = 0; i < SWAYS; i++, s++) {
        put_int(b, s->n);
        put(b, &s->cycle, sizeof s->cycle);
        put(b, &s->range, sizeof s->range);
        put(b, s->at, (size_t)s->n * sizeof *s->at);
    }
}

static void put_cover(StrBuf *b, const Cover *c)
{
    const i32 box[4] = { c->x0, c->y0, c->w, c->h };
    put(b, box, sizeof box);
    put_byte(b, c->outside);
    for (int i = 0; i < c->w * c->h; i++) {
        put_byte(b, !c->at[i] ? 0 : c->at[i] == &cover_full ? 1 : 2);
        if (c->at[i] && c->at[i] != &cover_full) put(b, c->at[i]->v, TILE * TILE);
    }
}

static void put_base(StrBuf *b, const Store *s, const Store *now)
{
    const i32 box[4] = { s->x0, s->y0, s->w, s->h };
    put(b, box, sizeof box);
    for (int i = 0; i < s->w * s->h; i++) {
        const Block *k = s->at[i];
        bool same = k && k == store_get(now, s->x0 + i % s->w, s->y0 + i / s->w);
        put_byte(b, !k ? 0 : same ? 2 : 1);
        if (k && !same) put(b, k->px, sizeof k->px);
    }
}

typedef VEC(const void *) Said;
static int place_of(const Said *v, const void *p) { for (int i = v->n - 1; i >= 0; i--) if (v->v[i] == p) return i; return -1; }

/* What several strokes have is said before the first of them, and called by its order. */
void ink_pack(const InkLog *last, const Store *now, StrBuf *b)
{
    int n;
    const InkLog **k = ink_list(last, &n);
    Said nib = { 0 }, sway = { 0 }, cover = { 0 };
    for (int i = 0; i < n; i++) {
        const InkLog *s = k[i];
        const Brush *p = &s->brush;
        if (s->kind == INK_BASE) { put_byte(b, 'B'); put_base(b, s->base, now); continue; }
        if (s->kind == INK_MOVE) { put_byte(b, 'M'); put(b, s->m, 6 * sizeof *s->m); continue; }
        if (p->nib && place_of(&nib, p->nib) < 0) { put_byte(b, 'N'); put_nib(b, p->nib); vec_push(&nib, p->nib); }
        if (s->sway && place_of(&sway, s->sway) < 0) { put_byte(b, 'W'); put_sway(b, s->sway->v); vec_push(&sway, s->sway); }
        if (s->within && place_of(&cover, s->within) < 0) { put_byte(b, 'C'); put_cover(b, s->within); vec_push(&cover, s->within); }
        put_byte(b, 'S');
        put(b, s->m, 6 * sizeof *s->m);
        put_int(b, (i32)p->color);
        const float v[5] = { p->size, p->hardness, p->opacity, p->flow, p->spacing };
        put(b, v, sizeof v);
        put(b, &p->way, sizeof p->way);
        put_byte(b, p->erase | p->by_size << 1 | p->by_flow << 2 | s->keep << 3);
        put_int(b, p->nib ? place_of(&nib, p->nib) : -1);
        put_int(b, s->sway ? place_of(&sway, s->sway) : -1);
        put_int(b, s->within ? place_of(&cover, s->within) : -1);
        put_int(b, s->w);
        put_int(b, s->h);
        put_int(b, p->tip.n);
        put(b, p->tip.at, (size_t)p->tip.n * sizeof *p->tip.at);
        put_int(b, s->n);
        put(b, s->pt, (size_t)s->n * sizeof *s->pt);
    }
    vec_free(&nib);
    vec_free(&sway);
    vec_free(&cover);
    mem_free((void *)k);
}

/* ---- reading: whatever it says, what comes out can be drawn ---- */

typedef struct { const u8 *p; size_t n; bool bad; } In;

static void take(In *in, void *to, size_t n)
{
    if (in->bad || n > in->n) { in->bad = true; memset(to, 0, n); return; }
    memcpy(to, in->p, n);
    in->p += n;
    in->n -= n;
}
static i32 take_int(In *in, i32 lo, i32 hi) { i32 v; take(in, &v, sizeof v); if (v < lo || v > hi) { in->bad = true; return lo; } return v; }
static int take_byte(In *in) { u8 v; take(in, &v, 1); return v; }
static double take_num(In *in, double lo, double hi) { double v; take(in, &v, sizeof v); if (!(v >= lo && v <= hi)) { in->bad = true; return lo; } return v; }
static float take_float(In *in, float lo, float hi) { float v; take(in, &v, sizeof v); if (!(v >= lo && v <= hi)) { in->bad = true; return lo; } return v; }
static void take_matrix(In *in, double m[static 9]) { memset(m, 0, 9 * sizeof *m); for (int i = 0; i < 6; i++) m[i] = take_num(in, -1e9, 1e9); }

static Nib *take_nib(In *in)
{
    i32 n = take_int(in, 0, 1 << 28);
    char *d = in->bad || (size_t)n > in->n ? NULL : mem_alloc((size_t)n + 1);
    if (!d) { in->bad = true; return NULL; }
    take(in, d, (size_t)n);
    d[n] = 0;
    double x = take_num(in, -1e9, 1e9), y = take_num(in, -1e9, 1e9), cell = take_num(in, 0, 1e9);
    i32 w = take_int(in, 1, NIB_MOST), h = take_int(in, 1, NIB_MOST);
    Nib *nib = nib_new(w, h);
    take(in, nib->at, (size_t)w * (size_t)h);
    nib_settle(nib);
    Form *f = d[0] && !in->bad ? form_read(d) : NULL;
    mem_free(d);
    if (!f) return nib;
    nib->x0 = x;
    nib->y0 = y;
    nib->cell = cell;
    Nib *curved = nib_curved(f, nib);
    nib_free(nib);
    return curved;
}

static Swaying *take_sway(In *in)
{
    Swaying *s = mem_alloc(sizeof *s);
    s->refs = 1;
    for (int i = 0; i < SWAYS; i++) {
        Sway *v = &s->v[i];
        v->n = take_int(in, 2, SWAY_POINTS);
        v->cycle = take_float(in, 1e-3f, 1e9f);
        v->range = take_float(in, 1e-6f, 1e9f);
        for (int k = 0; k < v->n; k++) {
            v->at[k][0] = take_float(in, 0, 1);
            v->at[k][1] = take_float(in, -1e9f, 1e9f);
            if (k && !(v->at[k][0] > v->at[k - 1][0])) in->bad = true;
        }
    }
    return s;
}

static Cover *take_cover(In *in)
{
    i32 x = take_int(in, -MOST_TILES, MOST_TILES), y = take_int(in, -MOST_TILES, MOST_TILES), w = take_int(in, 0, MOST_TILES), h = take_int(in, 0, MOST_TILES);
    if (in->bad || (size_t)w * (size_t)h > in->n) { in->bad = true; return NULL; }
    Cover *c = cover_new(x, y, w, h, false);
    c->outside = take_byte(in) ? 255 : 0;
    for (int i = 0; i < w * h && !in->bad; i++) {
        int kind = take_byte(in);
        u8 *to = kind == 2 ? cover_own(c, i) : NULL;
        if (kind == 1) c->at[i] = &cover_full;
        if (to) take(in, to, TILE * TILE); else if (kind == 2) in->bad = true;
    }
    return c;
}

static Store *take_base(In *in, const Store *now)
{
    i32 x = take_int(in, -MOST_TILES, MOST_TILES), y = take_int(in, -MOST_TILES, MOST_TILES), w = take_int(in, 0, 2 * MOST_TILES), h = take_int(in, 0, 2 * MOST_TILES);
    if (in->bad || (size_t)w * (size_t)h > in->n) { in->bad = true; return NULL; }
    Store *s = store_new(x, y, w, h);
    for (int i = 0; i < w * h && !in->bad; i++) {
        int kind = take_byte(in);
        if (!kind) continue;
        s->at[i] = kind == 2 ? block_ref(store_get(now, x + i % w, y + i / w)) : block_new();
        if (!s->at[i]) in->bad = true;
        else if (kind != 2) take(in, s->at[i]->px, sizeof s->at[i]->px);
    }
    return s;
}

InkLog *ink_unpack(const u8 *p, size_t n, const Store *now)
{
    In in = { p, n, false };
    VEC(Nib *) nib = { 0 };
    VEC(Swaying *) sway = { 0 };
    VEC(Cover *) cover = { 0 };
    InkLog *last = NULL;
    while (in.n && !in.bad) switch (take_byte(&in)) {
    case 'N': { Nib *v = take_nib(&in); if (v) vec_push(&nib, v); break; }
    case 'W': vec_push(&sway, take_sway(&in)); break;
    case 'C': { Cover *v = take_cover(&in); if (v) vec_push(&cover, v); break; }
    case 'B': { Store *s = take_base(&in, now); if (!s) break; if (last || in.bad) { store_free(s); in.bad = true; } else last = ink_base(s); break; }
    case 'M': { double m[9]; take_matrix(&in, m); if (!in.bad) last = ink_move(last, m); break; }
    case 'S': {
        InkLog like = { 0 };
        Brush *b = &like.brush;
        take_matrix(&in, like.m);
        take(&in, &b->color, sizeof b->color);
        b->size = take_float(&in, 1e-3f, 4e6f);
        b->hardness = take_float(&in, 0, 1);
        b->opacity = take_float(&in, 0, 1);
        b->flow = take_float(&in, 0, 1);
        b->spacing = take_float(&in, 1e-3f, 1e4f);
        b->way = take_num(&in, 0, 1e15);
        int flags = take_byte(&in);
        b->erase = flags & 1;
        b->by_size = flags >> 1 & 1;
        b->by_flow = flags >> 2 & 1;
        like.keep = flags >> 3 & 1;
        i32 a = take_int(&in, -1, nib.n - 1), s = take_int(&in, -1, sway.n - 1), c = take_int(&in, -1, cover.n - 1);
        if (a >= 0) b->nib = nib.v[a];
        if (s >= 0) b->sway = sway.v[s]->v;
        if (c >= 0) like.within = cover.v[c];
        like.w = take_int(&in, 0, 1 << 24);
        like.h = take_int(&in, 0, 1 << 24);
        b->tip.n = take_int(&in, 0, TIP_POINTS);
        for (int i = 0; i < b->tip.n; i++) { b->tip.at[i][0] = take_float(&in, 0, 1); b->tip.at[i][1] = take_float(&in, 0, 1); }
        i32 many = take_int(&in, 1, 1 << 28);
        if (b->tip.n == 1 || (b->sway && !b->nib) || in.bad || (size_t)many * 12 > in.n) { in.bad = true; break; }
        float (*pt)[3] = mem_alloc((size_t)many * sizeof *pt);
        for (int i = 0; i < many; i++) { pt[i][0] = take_float(&in, -1e7f, 1e7f); pt[i][1] = take_float(&in, -1e7f, 1e7f); pt[i][2] = take_float(&in, 0, 1); }
        if (!in.bad) last = ink_stroke(last, &like, (const float (*)[3])pt, many);
        mem_free(pt);
        break;
    }
    default: in.bad = true;
    }
    for (int i = 0; i < nib.n; i++) nib_free(nib.v[i]);
    for (int i = 0; i < sway.n; i++) mem_free(sway.v[i]);
    for (int i = 0; i < cover.n; i++) cover_free(cover.v[i]);
    vec_free(&nib);
    vec_free(&sway);
    vec_free(&cover);
    if (in.bad) { ink_free(last); return NULL; }
    return last;
}
