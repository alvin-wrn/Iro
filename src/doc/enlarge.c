#include "doc/enlarge.h"
#include "doc/ink.h"
#include "doc/transform.h"
#include "fx/fx.h"
#include "media/media.h"

#define ROOM (8 << 20)          /* pixels the effects of a layer may take: past it they are made smaller, and then stretched */

/* big: its pixels at that size, from the corner of the box; NULL: it is made of pixels, or nothing of it falls here. */
typedef struct { const Layer *l; Store *big; bool drawn; int box[4]; } One;

/* What a layer is drawn from: curves, or how it was painted. m: from there to the canvas. */
typedef struct { const Origin *o; const InkLog *ink; double m[9]; } Source;
#define MOST_DABS 4e9           /* pixels they may cover, counting each as many times as it is */

struct Enlarged {
    const Project *p;
    const Canvas *c;
    double zx, zy;
    int x, y, w, h;
    One *v;                     /* the layers that are seen */
    int n, first;               /* first: the lowest that is drawn */
};

static bool seen(const Layer *l) { return !layer_unseen(l) && l->opacity > 0; }
static u32 strength(const Layer *l) { return (u32)(l->opacity * 255 + 50) / 100; }

/* What it is drawn from: its own, or that of the layer it shows. m: from there to the canvas. */
static bool source(const Canvas *c, const Layer *l, Source *out)
{
    const Layer *is = l;
    static const double same[9] = { 1, 0, 0, 0, 1, 0 };
    const double *live = same;
    if (l->live.of) {
        int k = canvas_find_layer(c, l->live.of);
        if (k < 0) return false;
        is = &c->layer.v[k];
        live = l->live.m;
    }
    *out = (Source){ .o = is->origin, .ink = is->origin ? NULL : is->store->ink };
    if (is->origin ? is->origin->kind == ORIGIN_IMAGE : !out->ink || affine_bends(live)) return false;
    Affine a;
    memcpy(a.m, live, sizeof a.m);
    if (out->o) a = affine_after(&a, out->o->m);
    memcpy(out->m, a.m, sizeof a.m);
    return true;
}

bool enlarge_any(const Canvas *c)
{
    Source s;
    for (int i = 0; i < c->layer.n; i++) if (seen(&c->layer.v[i]) && source(c, &c->layer.v[i], &s)) return true;
    return false;
}

/* ---- drawing a layer ---- */

static Store *letters(const Enlarged *e, const Source *s, double sx, double sy, double x, double y, const int box[4])
{
    const Affine a = { { sx, 0, -x, 0, sy, -y } }, all = affine_after(&a, s->m);
    if (s->ink) return ink_draw(s->ink, all.m, box, false, MOST_DABS);
    Origin big = *s->o;         /* only to be read, and only here */
    memcpy(big.m, all.m, sizeof big.m);
    return s->o->kind == ORIGIN_SHAPE ? shapes_draw(&big, 0, 0, box) : letters_part(e->p, &big, box);
}

static Effects *grown(const Effects *from, double k)
{
    Effects *e = effects_new(from);
    for (int i = 0; i < e->n; i++) {
        Fx *f = &e->v[i];
        if (f->kind == FX_BLUR) f->v[BLUR_RADIUS] *= (float)k;
        if (f->kind == FX_HALO) for (int q = HALO_RIGHT; q <= HALO_Y; q++) f->v[q] *= (float)k;
    }
    return e;
}

static bool in_pieces(const Effects *e)
{
    for (int i = 0; i < e->n; i++) if (e->v[i].kind == FX_HALO && !e->v[i].off && e->v[i].v[HALO_ISLANDS] != 0) return true;
    return false;
}

/* From that corner and that size to the box. */
static Store *stretched(const Enlarged *e, const Store *s, double sx, double sy, double x, double y)
{
    const Affine a = { { sx, 0, x, 0, sy, y } };
    const int box[4] = { 0, 0, e->w, e->h };
    Store *to = store_new(0, 0, (e->w + TILE - 1) / TILE, (e->h + TILE - 1) / TILE);
    store_affine_again(s, to, &a, true, box);
    if (s->under) { to->under = stretched(e, s->under, sx, sy, x, y); to->how = s->how; to->under->how = s->under->how; }
    return to;
}

/* Its effects, at the biggest size for which there is room. */
static Store *dressed(const Enlarged *e, const Layer *l, const Source *of)
{
    double most = fmax(e->zx, e->zy), k = most;
    int shape[4], is[4], box[4], from[4];
    if (!store_bounds(l->store, shape)) return NULL;
    bool pieces = in_pieces(l->fx);
    for (;; k *= .8) {
        if (k <= 1) return stretched(e, l->shown, e->zx, e->zy, -e->x, -e->y);
        Effects *fx = grown(l->fx, k);
        double x = e->x * k / e->zx, y = e->y * k / e->zy, w = e->w * k / e->zx, h = e->h * k / e->zy;
        int reach = fx_reach(fx);
        /* what is seen of it, and what that is made from; the rest of the plane of a halo comes from its shape */
        const double end[4] = { shape[0] * k - x, shape[1] * k - y, shape[2] * k - x, shape[3] * k - y }, seen_[4] = { 0, 0, w, h };
        bool some = true;
        double room = 1;
        for (int i = 0; i < 4; i++) {
            is[i] = (int)(i < 2 ? floor(end[i]) : ceil(end[i]));
            box[i] = i < 2 ? imax((int)floor(seen_[i]) - 2, is[i] - reach) : imin((int)ceil(seen_[i]) + 2, is[i] + reach);
        }
        for (int i = 0; i < 2; i++) {
            some = some && box[i] < box[i + 2];
            from[i] = pieces ? is[i] : imax(is[i], box[i] - reach);
            from[i + 2] = pieces ? is[i + 2] : imin(is[i + 2], box[i + 2] + reach);
            room *= fmax((double)box[i + 2] - box[i] + 2 * reach, pieces ? (double)is[i + 2] - is[i] : 0);
        }
        if (!some) { effects_free(fx); return store_new(0, 0, 0, 0); }
        if (room > ROOM) { effects_free(fx); continue; }
        /* letters reach a pixel further than when they are small */
        for (int i = 0; i < 4; i++) from[i] += i < 2 ? -2 : 2;
        Store *s = from[0] < from[2] && from[1] < from[3] ? letters(e, of, k, k, x, y, from) : store_new(0, 0, 0, 0), *to = NULL;
        if (s) to = fx_part(s, fx, is, box, (const double[4]){ -x, -y, e->c->w * k - x, e->c->h * k - y });
        store_free(s);
        effects_free(fx);
        if (!to || (k == e->zx && k == e->zy)) return to;
        s = stretched(e, to, e->zx / k, e->zy / k, 0, 0);
        store_free(to);
        return s;
    }
}

Enlarged *enlarge_new(const Project *p, const Canvas *c, double zx, double zy, const int box[4])
{
    Enlarged *e = mem_alloc(sizeof *e);
    *e = (Enlarged){ .p = p, .c = c, .zx = zx, .zy = zy, .x = box[0], .y = box[1], .w = box[2] - box[0], .h = box[3] - box[1] };
    e->v = mem_alloc((size_t)c->layer.n * sizeof *e->v);
    e->first = c->layer.n;
    if (p->mode == CM_CMYK) print_prepare(p->print);
    for (int i = 0; i < c->layer.n; i++) {
        const Layer *l = &c->layer.v[i];
        Source from;
        if (!seen(l)) continue;
        One *o = &e->v[e->n++];
        bool any = source(c, l, &from);
        o->l = l;
        if (!any || !store_bounds(layer_seen(l), o->box)) continue;
        const int all[4] = { 0, 0, e->w, e->h };
        o->big = l->shown && effects_work(l->fx) ? dressed(e, l, &from) : letters(e, &from, zx, zy, box[0], box[1], all);
        o->drawn = o->big != NULL;      /* its font may be missing: then its pixels are all there is */
        if (o->drawn) e->first = imin(e->first, e->n - 1);
    }
    e->first = imin(e->first, e->n);
    return e;
}

const Origin *enlarge_origin(const Canvas *c, const Layer *l, double m[9])
{
    Source s;
    if (!source(c, l, &s) || !s.o) return NULL;
    memcpy(m, s.m, sizeof s.m);
    return s.o;
}

bool enlarge_can(const Canvas *c, const Layer *l) { Source s; return source(c, l, &s); }

Store *enlarge_layer(const Project *p, const Canvas *c, const Layer *l, double k, int *x, int *y)
{
    Source from;
    int box[4], b[4];
    bool some = false, any = source(c, l, &from);
    for (const Store *s = layer_seen(l); s; s = s->under) if (store_bounds(s, b)) {
        for (int i = 0; i < 4; i++) box[i] = !some ? b[i] : i < 2 ? imin(box[i], b[i]) : imax(box[i], b[i]);
        some = true;
    }
    if (!any || !some) return NULL;
    Enlarged e = { .p = p, .c = c, .zx = k, .zy = k, .x = (int)floor((box[0] - 1) * k), .y = (int)floor((box[1] - 1) * k) };
    e.w = (int)ceil((box[2] + 1) * k) - e.x;
    e.h = (int)ceil((box[3] + 1) * k) - e.y;
    const int all[4] = { 0, 0, e.w, e.h };
    *x = e.x;
    *y = e.y;
    return l->shown && effects_work(l->fx) ? dressed(&e, l, &from) : letters(&e, &from, k, k, e.x, e.y, all);
}

void enlarge_free(Enlarged *e)
{
    if (!e) return;
    for (int i = 0; i < e->n; i++) store_free(e->v[i].big);
    mem_free(e->v);
    mem_free(e);
}

bool enlarge_has(const Enlarged *e, int tx, int ty)
{
    double x0 = (e->x + tx * TILE) / e->zx, y0 = (e->y + ty * TILE) / e->zy, x1 = x0 + TILE / e->zx, y1 = y0 + TILE / e->zy;
    for (int i = e->first; i < e->n; i++) {
        const int *b = e->v[i].box;
        if (e->v[i].drawn && x0 < b[2] + 1 && x1 > b[0] - 1 && y0 < b[3] + 1 && y1 > b[1] - 1) return true;
    }
    return false;
}

/* ---- putting them together ---- */

typedef struct {
    int at[TILE], x0, n;        /* the column of the canvas each one shows, and from where to where */
    int row[TILE];
    u32 small_[TILE + 2], room[TILE + 2], big[TILE];
    u8 k[TILE];
} Work;

static bool crosses(const Store *s, int x0, int x1, int y0, int y1)
{
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) if (store_get(s, x, y)) return true;
    return false;
}

/* A piece of a row of the pixels of a layer, with its mask. */
static void take(const Store *s, const Cover *m, int x0, int n, int y, u32 *out)
{
    int ty = y / TILE;
    for (int i = 0; i < n;) {
        int x = x0 + i, tx = x / TILE, in = x % TILE, some = imin(TILE - in, n - i), at = y % TILE * TILE + in;
        const Block *b = store_get(s, tx, ty);
        if (!b) memset(out + i, 0, (size_t)some * sizeof *out);
        else if (m) cover_row(out + i, b->px + at, cover_tile(m, tx, ty) + at, some);
        else memcpy(out + i, b->px + at, (size_t)some * sizeof *out);
        i += some;
    }
}

static void of_pixels(Work *w, const Layer *l, const Store *s, Blend how, u32 *out)
{
    int last = -1;
    if (s->under) of_pixels(w, l, s->under, s->under->how, out);
    if (!crosses(s, w->x0 / TILE, (w->x0 + w->n - 1) / TILE, w->row[0] / TILE, w->row[TILE - 1] / TILE)) return;
    for (int y = 0; y < TILE; y++) {
        if (w->row[y] != last) {
            take(s, layer_mask(l), w->x0, w->n, last = w->row[y], w->small_);
            for (int x = 0; x < TILE; x++) w->big[x] = w->small_[w->at[x]];
        }
        blend_row(out + y * TILE, w->big, TILE, how, strength(l));
    }
}

static void of_drawn(Work *w, const Layer *l, const Store *s, Blend how, int tx, int ty, u32 *out)
{
    const Cover *m = layer_mask(l);
    const Block *b = store_get(s, tx, ty);
    if (s->under) of_drawn(w, l, s->under, s->under->how, tx, ty, out);
    if (!b) return;
    for (int y = 0; y < TILE; y++) {
        const u32 *px = b->px + y * TILE;
        if (m) {
            if (!y || w->row[y] != w->row[y - 1]) for (int x = 0; x < TILE; x++) w->k[x] = (u8)cover_at(m, w->x0 + w->at[x], w->row[y]);
            cover_row(w->big, px, w->k, TILE);
            px = w->big;
        }
        blend_row(out + y * TILE, px, TILE, how, strength(l));
    }
}

/* Those that are all of pixels go together before being made bigger, which is much less to do. */
static void lowest(const Enlarged *e, Work *w, u32 *out)
{
    int last = -1;
    for (int y = 0; y < TILE; y++) {
        u32 *o = out + y * TILE;
        if (w->row[y] == last) { memcpy(o, o - TILE, TILE * sizeof *o); continue; }
        last = w->row[y];
        for (int i = 0; i < w->n; i++) w->small_[i] = e->c->paper;
        for (int i = 0; i < e->first; i++) {
            const Layer *l = e->v[i].l;
            const Store *chain[FX_MOST + 1];
            int n = 0;
            for (const Store *s = layer_seen(l); s && n <= FX_MOST; s = s->under) chain[n++] = s;
            while (n--) {
                if (!crosses(chain[n], w->x0 / TILE, (w->x0 + w->n - 1) / TILE, last / TILE, last / TILE)) continue;
                take(chain[n], layer_mask(l), w->x0, w->n, last, w->room);
                blend_row(w->small_, w->room, w->n, n ? chain[n]->how : l->blend, strength(l));
            }
        }
        for (int x = 0; x < TILE; x++) o[x] = w->small_[w->at[x]];
    }
}

void enlarge_tile(const Enlarged *e, int tx, int ty, u32 *out)
{
    Work *w = mem_alloc(sizeof *w);
    const Canvas *c = e->c;
    for (int i = 0; i < TILE; i++) {
        w->at[i] = iclamp((int)floor((e->x + tx * TILE + i + .5) / e->zx), 0, c->w - 1);
        w->row[i] = iclamp((int)floor((e->y + ty * TILE + i + .5) / e->zy), 0, c->h - 1);
    }
    w->x0 = w->at[0];
    w->n = w->at[TILE - 1] - w->x0 + 1;
    for (int i = 0; i < TILE; i++) w->at[i] -= w->x0;
    lowest(e, w, out);
    for (int i = e->first; i < e->n; i++) {
        const One *o = &e->v[i];
        if (o->drawn) of_drawn(w, o->l, o->big, o->l->blend, tx, ty, out);
        else of_pixels(w, o->l, layer_seen(o->l), o->l->blend, out);
    }
    for (int y = 0; y < TILE; y++) color_mode_row(out + y * TILE, TILE, e->p->mode, e->p->print);
    mem_free(w);
}
