#include "doc/dab.h"
#include "doc/ink.h"
#include "jobs/jobs.h"

#define ROOM 8e8                        /* of those that are covered while the layer is dragged */
#define FINEST 1536                     /* radius of a shape that is drawn once and seen larger from there on */

static int down(int a) { return a >= 0 ? a / TILE : -((-a + TILE - 1) / TILE); }

InkLog *ink_ref(InkLog *k) { if (k) InterlockedIncrement(&k->refs); return k; }

/* One after another: there may be too many to go into each other. */
void ink_free(InkLog *k)
{
    while (k && !InterlockedDecrement(&k->refs)) {
        InkLog *before = k->before;
        store_free(k->base);
        nib_free(k->brush.nib);
        if (k->sway && !InterlockedDecrement(&k->sway->refs)) mem_free(k->sway);
        cover_free(k->within);
        mem_free(k->pt);
        mem_free(k);
        k = before;
    }
}

static InkLog *made(InkKind kind, InkLog *before, u64 bytes)
{
    InkLog *k = mem_alloc(sizeof *k);
    k->refs = 1;
    k->kind = kind;
    k->before = before;
    k->bytes = bytes + sizeof *k + (before ? before->bytes : 0);
    return k;
}

InkLog *ink_base(Store *s)
{
    InkLog *k = made(INK_BASE, NULL, 0);
    k->base = s;
    return k;
}

InkLog *ink_move(InkLog *before, const double m[static 9])
{
    static const double same[9] = { 1, 0, 0, 0, 1, 0 };
    Affine a;
    if (affine_bends(m)) { ink_free(before); return NULL; }
    memcpy(a.m, m, sizeof a.m);
    if (!before) return NULL;
    if (before->kind == INK_MOVE) {
        InkLog *under = ink_ref(before->before);
        a = affine_after(&a, before->m);
        ink_free(before);
        before = under;
    }
    if (!memcmp(a.m, same, 6 * sizeof *same)) return before;
    InkLog *k = made(INK_MOVE, before, 0);
    memcpy(k->m, a.m, sizeof k->m);
    return k;
}

InkLog *ink_stroke(InkLog *before, const InkLog *like, const float (*pt)[3], int n)
{
    InkLog *k = made(INK_STROKE, before, (u64)n * sizeof *pt);
    const InkLog *last = before;
    while (last && last->kind == INK_MOVE) last = last->before;
    memcpy(k->m, like->m, sizeof k->m);
    k->brush = like->brush;
    k->keep = like->keep;
    k->w = like->w;
    k->h = like->h;
    /* most are made with the same brush as the one before */
    Nib *nib = last && last->kind == INK_STROKE && last->brush.nib && like->brush.nib && nib_same(last->brush.nib, like->brush.nib) ? last->brush.nib : like->brush.nib;
    k->brush.nib = nib_ref(nib);
    if (nib && nib != (last ? last->brush.nib : NULL)) k->bytes += (u64)nib->w * (u64)nib->h + (nib->form ? (u64)nib->form->nodes * sizeof *nib->form->node : 0);
    if (like->brush.sway) {
        if (last && last->sway && !memcmp(last->sway->v, like->brush.sway, sizeof last->sway->v)) { k->sway = last->sway; InterlockedIncrement(&k->sway->refs); }
        else {
            k->sway = mem_alloc(sizeof *k->sway);
            k->sway->refs = 1;
            memcpy(k->sway->v, like->brush.sway, sizeof k->sway->v);
            k->bytes += sizeof *k->sway;
        }
        k->brush.sway = k->sway->v;
    }
    k->within = cover_ref(like->within);
    k->n = n;
    k->pt = mem_alloc((size_t)n * sizeof *k->pt);
    memcpy(k->pt, pt, (size_t)n * sizeof *k->pt);
    float r = k->brush.size * fmax2(1, k->brush.sway ? sway_most(k->brush.sway) : 1) + 2;
    for (int i = 0; i < n; i++) for (int q = 0; q < 4; q++) {
        float v = pt[i][q & 1] + (q < 2 ? -r : r);
        k->box[q] = !i ? v : q < 2 ? fmin2(k->box[q], v) : fmax2(k->box[q], v);
    }
    return k;
}

const InkLog **ink_list(const InkLog *last, int *n)
{
    int many = 0;
    for (const InkLog *k = last; k; k = k->before) many++;
    const InkLog **v = mem_alloc((size_t)(many + 1) * sizeof *v);
    *n = many;
    for (const InkLog *k = last; k; k = k->before) v[--many] = k;
    return v;
}

void ink_walk(const InkLog *k, InkDab put, void *ctx)
{
    Walk w = { 0 };
    for (int i = 0; i < k->n; i++) walk_to(&w, &k->brush, k->pt[i][0], k->pt[i][1], k->pt[i][2], put, ctx);
}

/* ---- drawing it again ---- */

typedef struct {
    const InkLog *k;
    Affine see, back;                   /* from the canvas it was painted on to here, and back */
    const Stamp *stamp;
    float *tip;
    int from, n, box[4];                /* its dabs, and what they touch */
    bool plain;                         /* nothing is cut from it */
} One;

typedef struct { Nib *nib; float r; Stamp *s; } Made;
typedef struct {
    VEC(One) v;
    VEC(Dab) dab;
    VEC(Made) shape;
    double cost, held;                  /* held: the pixels of the shapes */
    const int *box;
    const One *now;
    Affine through;
    Store *to;
} Draw;

static void placed(void *ctx, float x, float y, float r, float alpha, double way)
{
    Draw *w = ctx;
    const Brush *b = &w->now->k->brush;
    One *o = &w->v.v[w->v.n - 1];
    Dab d;
    if (!dab_place(b, w->now->stamp, w->through.m, x, y, r, alpha, way, &d)) return;
    float hx = b->nib || !d.even ? d.print.hx : d.r + 1, hy = b->nib || !d.even ? d.print.hy : d.r + 1;
    double at[4] = { fmax(w->box[0], floor(d.x - hx)), fmax(w->box[1], floor(d.y - hy)), fmin(w->box[2], ceil(d.x + hx)), fmin(w->box[3], ceil(d.y + hy)) };
    if (!(at[0] < at[2] && at[1] < at[3])) return;
    for (int i = 0; i < 4; i++) o->box[i] = i < 2 ? imin(o->box[i], (int)at[i]) : imax(o->box[i], (int)at[i]);
    w->cost += (at[2] - at[0]) * (at[3] - at[1]);
    vec_push(&w->dab, d);
}

/* exact: as finely as when it was painted, so that it is the same. If not, those of similar sizes are one. */
static const Stamp *shape_for(Draw *w, Nib *nib, float r, bool exact)
{
    float fine = 8;
    while (fine < r && fine < FINEST) fine *= 2;
    fine = exact && w->held < 1e8 ? fmax2(r, .5f) : fmin2(fine, FINEST);
    for (int i = w->shape.n - 1; i >= 0; i--) if (fabsf(w->shape.v[i].r - fine) < fine * .002f && (w->shape.v[i].nib == nib || nib_same(w->shape.v[i].nib, nib))) return w->shape.v[i].s;
    Stamp *s = mem_alloc(sizeof *s);
    stamp_make(s, nib, fine);
    w->held += (double)s->n[0] * s->n[0];
    vec_push(&w->shape, ((Made){ nib, fine, s }));
    return s;
}

/* Is any of it in the box? */
static bool reaches(const InkLog *k, const double m[static 9], const int box[4])
{
    double at[4] = { 1e30, 1e30, -1e30, -1e30 }, p[2];
    for (int i = 0; i < 4; i++) {
        affine_at(m, k->box[i & 1 ? 2 : 0], k->box[i & 2 ? 3 : 1], &p[0], &p[1]);
        for (int q = 0; q < 4; q++) at[q] = q < 2 ? fmin(at[q], p[q]) : fmax(at[q], p[q - 2]);
    }
    return at[0] < box[2] + 2 && at[1] < box[3] + 2 && at[2] > box[0] - 2 && at[3] > box[1] - 2;
}

static bool square(const Affine *a) { return (a->m[1] == 0 && a->m[3] == 0) || (a->m[0] == 0 && a->m[4] == 0); }

static float selected(const Cover *c, double x, double y)
{
    double fx = floor(x - .5), fy = floor(y - .5), u = x - .5 - fx, v = y - .5 - fy;
    int i = (int)fx, k = (int)fy;
    return (float)((cover_at(c, i, k) * (1 - u) + cover_at(c, i + 1, k) * u) * (1 - v) + (cover_at(c, i, k + 1) * (1 - u) + cover_at(c, i + 1, k + 1) * u) * v) / 255;
}

static void tile(int i, void *ctx)
{
    const Draw *w = ctx;
    Block **at = &w->to->at[i];
    int ox = (w->to->x0 + i % w->to->w) * TILE, oy = (w->to->y0 + i / w->to->w) * TILE;
    u16 *cover = NULL;
    for (int q = 0; q < w->v.n; q++) {
        const One *o = &w->v.v[q];
        const InkLog *k = o->k;
        const Brush *b = &k->brush;
        if (o->box[0] >= ox + TILE || o->box[1] >= oy + TILE || o->box[2] <= ox || o->box[3] <= oy) continue;
        if (!*at && (b->erase || k->keep)) continue;
        int box[4] = { TILE, TILE, 0, 0 };
        if (!cover && !(cover = malloc(TILE * TILE * sizeof *cover))) return;
        memset(cover, 0, TILE * TILE * sizeof *cover);
        for (int d = 0; d < o->n; d++) dab_cover(b, o->stamp, o->tip, &w->dab.v[o->from + d], ox, oy, cover, box);
        if (box[0] >= box[2] || box[1] >= box[3] || (!*at && !(*at = block_new()))) continue;
        u32 opacity = (u32)(b->opacity * 65535 + .5f), *px = (*at)->px;
        const double *m = o->back.m;
        bool cut = !o->plain;
        if (cut && !k->within) {        /* is any of it outside? */
            bool out = false;
            for (int c = 0; c < 4; c++) {
                double x = 0, y = 0;
                affine_at(m, ox + (c & 1 ? box[2] : box[0]), oy + (c & 2 ? box[3] : box[1]), &x, &y);
                out |= x < 0 || y < 0 || x > k->w || y > k->h;
            }
            cut = out;
        }
        for (int y = box[1]; y < box[3]; y++) for (int x = box[0]; x < box[2]; x++) {
            u32 c = cover[y * TILE + x], *p = &px[y * TILE + x];
            if (!c) continue;
            u32 s = (u32)((u64)c * opacity / 65535);
            if (cut) {
                double u = 0, v = 0;
                affine_at(m, ox + x + .5, oy + y + .5, &u, &v);
                if (u < 0 || v < 0 || u >= k->w || v >= k->h) continue;
                if (k->within) s = (u32)((float)s * selected(k->within, u, v) + .5f);
            }
            if (!k->keep) *p = mix_pixel(*p, b->color, s, b->erase);
            else if (!b->erase) *p = mix_inside(*p, b->color, s);
        }
    }
    free(cover);
}

Store *ink_draw(const InkLog *last, const double m[static 9], const int box[4], bool smooth, double most)
{
    int n;
    const InkLog **list = ink_list(last, &n);
    Affine *see = mem_alloc((size_t)(n + 1) * sizeof *see), to = { { 0 } };
    int x0 = down(box[0]), y0 = down(box[1]);
    Draw w = { .box = box, .to = store_new(x0, y0, down(box[2] - 1) + 1 - x0, down(box[3] - 1) + 1 - y0) };
    bool ok = !affine_bends(m);
    memcpy(to.m, m, sizeof to.m);
    for (int i = n - 1; i >= 0; i--) { if (list[i]->kind == INK_MOVE) to = affine_after(&to, list[i]->m); see[i] = to; }
    for (int i = 0; i < n && ok; i++) {
        const InkLog *k = list[i];
        if (k->kind == INK_BASE) store_affine_again(k->base, w.to, &see[i], smooth, box);
        if (k->kind != INK_STROKE) continue;
        One o = { .k = k, .see = see[i], .from = w.dab.n, .box = { INT_MAX, INT_MAX, INT_MIN, INT_MIN } };
        if (!affine_invert(&see[i], &o.back)) continue;
        w.through = affine_after(&see[i], k->m);
        const double *t = w.through.m;
        if (!reaches(k, t, box)) continue;
        double size = sqrt(fabs(t[0] * t[4] - t[1] * t[3])), painted = sqrt(fabs(k->m[0] * k->m[4] - k->m[1] * k->m[3]));
        if (k->brush.nib) o.stamp = shape_for(&w, k->brush.nib, (float)(k->brush.size / 2 * size) * sway_most(k->brush.sway), fabs(size - painted) < 1e-6 * painted);
        else if (k->brush.tip.n) { o.tip = mem_alloc((TIP_TABLE + 2) * sizeof *o.tip); tip_table(&k->brush.tip, o.tip); o.tip[TIP_TABLE + 1] = o.tip[TIP_TABLE]; }
        vec_push(&w.v, o);
        w.now = &w.v.v[w.v.n - 1];
        ink_walk(k, placed, &w);
        One *in = &w.v.v[w.v.n - 1];
        in->n = w.dab.n - in->from;
        if (!in->n) { mem_free(in->tip); w.v.n--; }
        ok = w.cost < most;
    }
    if (ok) jobs_for(w.to->w * w.to->h, tile, &w);
    else { store_free(w.to); w.to = NULL; }
    for (int i = 0; i < w.v.n; i++) mem_free(w.v.v[i].tip);
    for (int i = 0; i < w.shape.n; i++) { stamp_free(w.shape.v[i].s); mem_free(w.shape.v[i].s); }
    vec_free(&w.v);
    vec_free(&w.dab);
    vec_free(&w.shape);
    mem_free(see);
    mem_free((void *)list);
    return w.to;
}

Store *ink_affine(const Store *s, const Affine *a, bool smooth, int tw, int th)
{
    Store *n = store_affine(s, a, smooth, tw, th);
    if (!s->ink || affine_bends(a->m)) return n;
    InkLog *k = ink_move(ink_ref(s->ink), a->m);
    bool whole = square(a) && fabs(fabs(a->m[0]) + fabs(a->m[1]) - 1) < 1e-9 && fabs(fabs(a->m[3]) + fabs(a->m[4]) - 1) < 1e-9 && a->m[2] == floor(a->m[2]) && a->m[5] == floor(a->m[5]);
    if (!whole) {                       /* and if not, the pixels are already exact */
        const double same[9] = { 1, 0, 0, 0, 1, 0 };
        const int box[4] = { n->x0 * TILE, n->y0 * TILE, (n->x0 + n->w) * TILE, (n->y0 + n->h) * TILE };
        Store *again = ink_draw(k, same, box, smooth, ROOM);
        if (again) { store_free(n); n = again; }
    }
    n->ink = k;
    return n;
}
