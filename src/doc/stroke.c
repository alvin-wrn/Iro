/* Strokes and filters, on the active layer. */
#include "doc/dress.h"
#include "doc/live.h"
#include "doc/paint_internal.h"
#include "doc/stamp.h"
#include "jobs/jobs.h"
#include "media/retouch.h"

typedef struct { float x, y, r, alpha; Imprint print; } Dab;       /* print: when it has a shape of its own */

/* A tile the stroke has touched: how covered it is so far, and what was there.
   The result is always worked out from both, so a stroke never adds to itself
   beyond its opacity. */
typedef struct { int tx, ty; u16 *cover; Block *before; u8 *was, *mask; } Touched;     /* was and mask: when it paints on the mask */

static Brush brush;
static float tip[TIP_TABLE + 2];          /* if it has one; the last one twice */
static Stamp shape;                     /* of the last one: the next is often the same */
static Sway sway[SWAYS];                /* brush.sway, when there is */
static double gone;                     /* the way since the first touch */
static bool stroking, has_last, keep_alpha;
static Canvas *canvas;                  /* those of `work` at the beginning of the stroke */
static const Layer *layer;
static int which;                       /* its place in the canvas */
static const Cover *within;             /* what is selected of it; `own_within` when it was made for this */
static Cover *own_within;
static Affine through;                  /* from where the mouse is to there: painting on a layer that shows another is painting on that one */
static float finer;
static Store *store;
/* On a text, what is painted goes to its letters. Until the stroke ends it is over a copy of
   the layer, and so it is with a mask; this is the project without it. */
static Project *unwritten;
static Cover *mask;                     /* what is painted on, if it is not the pixels */
static int grey;                        /* and with what */
static float last_x, last_y, last_p, rest;      /* rest: how much of the way to the next dab is done, of 1 */
static VEC(Touched) touched;
static u8 *looked;                      /* by tiles of the canvas: whether it is there, or was found not to be needed */
static VEC(Dab) dabs;

/* Those that show it get pixels of their own: the ones there are belong also to the project before. */
static void apart(Canvas *c, u32 of)
{
    for (int k = 0; k < c->layer.n; k++) {
        Layer *l = &c->layer.v[k];
        if (l->live.of != of) continue;
        Store *s = store_copy(l->store), *seen = l->shown ? store_copy(l->shown) : NULL;
        store_free(l->store);
        store_free(l->shown);
        l->store = s;
        l->shown = seen;
    }
}

static bool can_paint(bool letters)
{
    if (!work) return false;
    canvas = work->canvas.v[work->active];
    which = canvas->active;
    const Layer *l = &canvas->layer.v[which];
    through = (Affine){ { 1, 0, 0, 0, 1, 0 } };
    finer = 1;
    within = canvas->selected;
    cover_free(own_within);
    own_within = NULL;
    if (l->follow) { work_refuse("layer.follows"); return false; }
    if (l->live.of) {
        if (layer_still(l)) { work_refuse("layer.is.locked"); return false; }
        if (layer_unseen(l)) { work_refuse("layer.is.hidden"); return false; }
        which = canvas_find_layer(canvas, l->live.of);
        through = live_back(&l->live);
        finer = (float)sqrt(fabs(through.m[0] * through.m[4] - through.m[1] * through.m[3]));
        if (within) within = own_within = cover_move(within, through.m, true, canvas->tw, canvas->th);
        l = &canvas->layer.v[which];
    }
    if (layer_still(l)) { work_refuse("layer.is.locked"); return false; }
    bool on_mask = letters && l->mask && l->on_mask, text = !on_mask && l->origin && l->origin->kind == ORIGIN_TEXT;
    mask = NULL;
    if (l->origin && !text && !on_mask) { work_refuse(l->origin->kind == ORIGIN_SHAPE ? "layer.is.shape" : "layer.is.image"); return false; }
    if (text && !(letters && retouch_can(work, l->origin))) { work_refuse(letters ? "layer.text.lost" : "layer.is.text"); return false; }
    if (layer_unseen(l)) { work_refuse("layer.is.hidden"); return false; }
    if (text || (work_quiet() && !on_mask)) {          /* among many changes, the pixels of before are of the project before */
        Project *was = work;
        work = project_copy(was);
        if (text) unwritten = was; else project_free(was);
        canvas = project_edit(work, work->active);
        if (work_quiet()) canvas_dress(canvas);
        Layer *own = &canvas->layer.v[which];
        apart(canvas, own->id);
        Store *s = store_copy(own->store), *seen = own->shown ? store_copy(own->shown) : NULL;
        store_free(own->store);
        store_free(own->shown);
        own->store = s;
        own->shown = seen;
        l = own;
        for (int k = 0; k < canvas->layer.n; k++) if (canvas->layer.v[k].live.of == own->id) { store_free(canvas->layer.v[k].made.store); canvas->layer.v[k].made.store = store_ref(s); }
    }
    if (on_mask) {
        unwritten = work;
        work = project_copy(unwritten);
        canvas = project_edit(work, work->active);
        Layer *own = &canvas->layer.v[which];
        mask = cover_copy(own->mask);
        cover_free(own->mask);
        own->mask = mask;
        l = own;
        u32 c = brush.color;
        grey = brush.erase ? 0 : (int)((c >> 16 & 255) * 299 + (c >> 8 & 255) * 587 + (c & 255) * 114 + 500) / 1000;
    }
    layer = l;
    store = l->store;
    keep_alpha = l->keep_alpha;
    return true;
}

static u32 mix_pixel(u32 base, u32 color, u32 k, bool erase)
{
    /* k of 65535 */
    u32 inv = 65535 - k, out = 0;
    for (int sh = 0; sh < 32; sh += 8) {
        u32 v = (base >> sh & 255) * inv + (erase ? 0 : (color >> sh & 255) * k);
        out |= (v + 32767) / 65535 << sh;
    }
    return out;
}

/* The colour as opaque as what is there. */
static u32 mix_inside(u32 base, u32 color, u32 k)
{
    u32 a = base >> 24, c = a << 24;
    for (int sh = 0; sh < 24; sh += 8) c |= ((color >> sh & 255) * a + 127) / 255 << sh;
    return a << 24 | (mix_pixel(base, c, k, false) & 0xFFFFFF);
}

/* What a tip paints there, and at its edge only on the part of the pixel that is inside. */
static inline float tip_at(float dist, float r, float outer)
{
    float t = fmin2(dist / r, 1) * TIP_TABLE;
    int i = (int)t;
    return (tip[i] + (tip[i + 1] - tip[i]) * (t - (float)i)) * fclamp(outer - dist, 0, 1);
}

static void print(Touched *t, const Imprint *p, int ox, int oy, int box[4])
{
    int x0 = imax(0, (int)floorf(p->x - p->hx) - ox), x1 = imin(TILE, (int)ceilf(p->x + p->hx) - ox);
    int y0 = imax(0, (int)floorf(p->y - p->hy) - oy), y1 = imin(TILE, (int)ceilf(p->y + p->hy) - oy);
    if (x0 >= x1 || y0 >= y1) return;
    for (int y = y0; y < y1; y++) stamp_row(&shape, p, x0 + ox, y + oy, x1 - x0, t->cover + y * TILE + x0);
    box[0] = imin(box[0], x0); box[1] = imin(box[1], y0);
    box[2] = imax(box[2], x1); box[3] = imax(box[3], y1);
}

static void stamp(Touched *t, const Dab *d, int ox, int oy, int box[4])
{
    if (brush.nib) { print(t, &d->print, ox, oy, box); return; }
    float r = fmax2(d->r, .5f), inner = fmin2(r * brush.hardness, r - .5f), outer = r + .5f, soft = 1 / (outer - inner);
    int x0 = imax(0, (int)floorf(d->x - outer) - ox), x1 = imin(TILE, (int)ceilf(d->x + outer) - ox);
    int y0 = imax(0, (int)floorf(d->y - outer) - oy), y1 = imin(TILE, (int)ceilf(d->y + outer) - oy);
    if (x0 >= x1 || y0 >= y1) return;
    for (int y = y0; y < y1; y++) {
        float dy = (float)(y + oy) + .5f - d->y;
        u16 *row = t->cover + y * TILE;
        for (int x = x0; x < x1; x++) {
            float dx = (float)(x + ox) + .5f - d->x, dist = sqrtf(dx * dx + dy * dy);
            if (dist >= outer) continue;
            float k = brush.tip.n ? 0 : fclamp((outer - dist) * soft, 0, 1);
            k = (brush.tip.n ? tip_at(dist, r, outer) : k * k * (3 - 2 * k)) * d->alpha;
            float c = (float)row[x];
            row[x] = (u16)(c + (65535 - c) * k + .5f);
        }
    }
    box[0] = imin(box[0], x0); box[1] = imin(box[1], y0);
    box[2] = imax(box[2], x1); box[3] = imax(box[3], y1);
}

static void work_tile(int i, void *ctx)
{
    (void)ctx;
    Touched *t = &touched.v[i];
    int box[4] = { TILE, TILE, 0, 0 };
    for (int k = 0; k < dabs.n; k++) stamp(t, &dabs.v[k], t->tx * TILE, t->ty * TILE, box);
    /* past the edge of the picture there is nothing to paint */
    box[2] = imin(box[2], canvas->w - t->tx * TILE);
    box[3] = imin(box[3], canvas->h - t->ty * TILE);
    if (box[0] >= box[2] || box[1] >= box[3]) return;
    const u8 *only = within ? cover_tile(within, t->tx, t->ty) : NULL;
    u32 opacity = (u32)(brush.opacity * 65535 + .5f), *px = mask ? NULL : store_get(store, t->tx, t->ty)->px;
    for (int y = box[1]; y < box[3]; y++) {
        const u16 *c = t->cover + y * TILE;
        for (int x = box[0]; x < box[2]; x++) {
            if (!c[x]) continue;
            u32 k = (u32)((u64)c[x] * opacity / 65535);
            if (only) k = k * only[y * TILE + x] / 255;
            if (mask) { t->mask[y * TILE + x] = (u8)((t->was[y * TILE + x] * (65535 - k) + (u32)grey * k + 32767) / 65535); continue; }
            u32 base = t->before ? t->before->px[y * TILE + x] : 0;
            if (!keep_alpha) px[y * TILE + x] = mix_pixel(base, brush.color, k, brush.erase);
            else if (!brush.erase) px[y * TILE + x] = mix_inside(base, brush.color, k);
        }
    }
    if (mask || !layer->shown) view_box(canvas, which, t->tx, t->ty, box);
}

static void touch(int tx, int ty)
{
    u8 *known = &looked[ty * canvas->tw + tx];
    if (*known) return;
    *known = 1;
    if (within && cover_none(within, tx, ty)) return;
    if (mask) {
        Touched t = { .tx = tx, .ty = ty, .cover = calloc(TILE * TILE, sizeof(u16)), .was = malloc(TILE * TILE) };
        if (!t.was || !t.cover) { free(t.was); free(t.cover); return; }
        memcpy(t.was, cover_tile(mask, tx, ty), TILE * TILE);
        vec_push(&touched, t);
        return;
    }
    Block **at = &store->at[store_index(store, tx, ty)];
    if (!*at && (brush.erase || keep_alpha)) return;        /* nothing there, and nothing will be */
    Block *own = *at ? block_copy(*at) : block_new();
    Touched t = { .tx = tx, .ty = ty, .cover = calloc(TILE * TILE, sizeof(u16)), .before = *at };
    if (!own || !t.cover) { block_free(own); free(t.cover); return; }   /* without a copy there is no undo: leave it alone */
    *at = own;
    vec_push(&touched, t);
}

void stroke_flush(void)
{
    if (!dabs.n || !stroking) { dabs.n = 0; return; }
    int box[4] = { 1 << 30, 1 << 30, -(1 << 30), -(1 << 30) }, seen[4];
    for (int i = 0; i < dabs.n; i++) {
        const Dab *d = &dabs.v[i];
        float r = d->r + 1;
        box[0] = imin(box[0], (int)floorf(d->x - r)); box[1] = imin(box[1], (int)floorf(d->y - r));
        box[2] = imax(box[2], (int)ceilf(d->x + r)); box[3] = imax(box[3], (int)ceilf(d->y + r));
        int x0 = imax(0, (int)floorf((d->x - r) / TILE)), x1 = imin(canvas->tw - 1, (int)floorf((d->x + r) / TILE));
        int y0 = imax(0, (int)floorf((d->y - r) / TILE)), y1 = imin(canvas->th - 1, (int)floorf((d->y + r) / TILE));
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) touch(x, y);
    }
    /* somebody may have taken a copy since the last time */
    for (int i = 0; mask && i < touched.n; i++) {
        Touched *t = &touched.v[i];
        if ((t->mask = cover_own(mask, (t->ty - mask->y0) * mask->w + t->tx - mask->x0)) != NULL) continue;
        free(t->was);
        free(t->cover);
        vec_remove(&touched, i);
        i--;
    }
    jobs_for(touched.n, work_tile, NULL);
    dabs.n = 0;
    if (!mask) work_lives(canvas, layer, box);
    if (layer->shown && !mask) { layer_dress_again(canvas, layer, box, seen); view_area(canvas, which, seen); }
    if (!work_quiet()) view_refresh(false);
    work_notify(false);
}

static void dab(float x, float y, float r, float alpha, double way)
{
    const double *m = through.m;
    Dab d = { (float)(m[0] * x + m[1] * y + m[2]), (float)(m[3] * x + m[4] * y + m[5]), r * finer, alpha, { 0 } };
    if (brush.nib) {
        float f[4], k;
        sway_form(brush.sway, way, fmax2(r, .5f), f, &k);
        /* and seen through where it is painted: there it may be turned, or the other way around */
        const float a = (float)m[0], b = (float)m[1], c = (float)m[3], e = (float)m[4];
        const float own[4] = { a * f[0] + b * f[2], a * f[1] + b * f[3], c * f[0] + e * f[2], c * f[1] + e * f[3] };
        if (!stamp_print(&shape, own, d.x, d.y, alpha * k, &d.print)) return;
        d.r = fmax2(d.print.hx, d.print.hy);
    }
    vec_push(&dabs, d);
    if (dabs.n >= 64) stroke_flush();           /* so that a long line is seen growing */
}
void stroke_dab(float x, float y, float r, float alpha) { if (stroking) dab(x, y, r, alpha, 0); }

/* One dab as the pressure leaves it. Returns how far the next one goes. */
static float press(float x, float y, float p, double way, bool draw)
{
    float size = brush.by_size ? fmax2(brush.size * p, fmin2(brush.size, 1)) : brush.size;
    if (draw) dab(x, y, size / 2, brush.by_flow ? brush.flow * p : brush.flow, way);
    return fmax2(.5f, size * brush.spacing);
}

void stroke_to(float x, float y, float pressure)
{
    if (!stroking) return;
    float p = fclamp(pressure, 0, 1);
    if (!has_last) { press(x, y, p, 0, true); rest = 0; gone = 0; }
    else {
        float dx = x - last_x, dy = y - last_y, len = hypotf(dx, dy), t = 0;
        /* the distance between them changes with their size */
        while (len > 0) {
            float step = press(0, 0, last_p + (p - last_p) * t / len, 0, false), left = (1 - rest) * step;
            if (t + left > len) { rest += (len - t) / step; break; }
            t += left;
            rest = 0;
            press(last_x + dx * t / len, last_y + dy * t / len, last_p + (p - last_p) * t / len, gone + t, true);
        }
        gone += len;
    }
    last_x = x;
    last_y = y;
    last_p = p;
    has_last = true;
}
void stroke_begin(const Brush *b)
{
    stroke_end();
    nib_free(brush.nib);
    brush = *b;
    nib_ref(brush.nib);
    if (brush.sway) { memcpy(sway, brush.sway, sizeof sway); brush.sway = sway; }
    if (brush.tip.n) { tip_table(&brush.tip, tip); tip[TIP_TABLE + 1] = tip[TIP_TABLE]; }
    has_last = false;
    gone = 0;
    stroking = !(brush.nib && brush.nib->reach <= 0) && can_paint(true);
    if (stroking && brush.nib) stamp_make(&shape, brush.nib, brush.size / 2 * finer * sway_most(brush.sway));
    mem_free(looked);
    looked = stroking ? mem_alloc((size_t)canvas->tw * (size_t)canvas->th) : NULL;
}

/* The project with the stroke becomes the one there is, or it is as if it had not been. */
static void settle(bool any)
{
    if (any) {
        canvas_dress(canvas);              /* a mask is seen in those that show it when the stroke ends */
        view_mark_changes(unwritten, work);
        work_step(unwritten);
        work_changed();
    } else {
        view_mark_changes(work, unwritten);
        project_free(work);
        work = unwritten;
    }
    unwritten = NULL;
    mask = NULL;
    stroking = false;
    work_notify(true);
    if (any) work_refit(canvas->id);
}

static void write_mask(void)
{
    bool any = touched.n > 0;
    for (int i = 0; i < touched.n; i++) { free(touched.v[i].was); free(touched.v[i].cover); }
    touched.n = 0;
    if (any) {
        InterlockedIncrement(&canvas->surface->thumb.rev);
        InterlockedIncrement(&mask->thumb.rev);
    }
    settle(any);
}

/* The letters take what was painted on them, or nothing happened. */
static void write_down(void)
{
    VEC(Inked) v = { 0 };
    for (int i = 0; i < touched.n; i++) {
        const Touched *t = &touched.v[i];
        const u8 *only = within ? cover_tile(within, t->tx, t->ty) : NULL;
        for (int k = 0; only && k < TILE * TILE; k++) t->cover[k] = (u16)(t->cover[k] * only[k] / 255);
        vec_push(&v, ((Inked){ t->tx, t->ty, t->cover, keep_alpha && t->before ? t->before->px : NULL }));
    }
    Layer *own = &canvas->layer.v[which];
    Origin *o = retouch_take(work, own->origin, &(Ink){ v.v, v.n, brush.color, brush.opacity, brush.erase });
    for (int i = 0; i < touched.n; i++) { block_free(touched.v[i].before); free(touched.v[i].cover); }
    vec_free(&v);
    touched.n = 0;
    if (o) {
        origin_free(own->origin);
        own->origin = o;
    }
    settle(o != NULL);
}

void stroke_end(void)
{
    if (!stroking) return;
    stroke_flush();
    if (unwritten) { if (mask) write_mask(); else write_down(); return; }
    SavedVec v = { 0 };
    for (int i = 0; i < touched.n; i++) {
        vec_push(&v, ((Saved){ touched.v[i].tx, touched.v[i].ty, touched.v[i].before }));
        free(touched.v[i].cover);
    }
    if (touched.n) {
        InterlockedIncrement(&canvas->surface->thumb.rev);
        InterlockedIncrement(&store->thumb.rev);
    }
    touched.n = 0;
    bool any = v.n > 0;
    work_step_blocks(canvas->id, store, &v);
    if (any) work_changed();
    stroking = false;
    work_notify(false);
    if (any) work_refit(canvas->id);
}

/* ---- filters ---- */

typedef struct { PaintFilter fn; void *user; Saved *saved; } FilterRun;

static void filter_tile(int i, void *ctx)
{
    FilterRun *f = ctx;
    int tx = i % canvas->tw, ty = i / canvas->tw, x = tx * TILE, y = ty * TILE;
    Block **at = &store->at[store_index(store, tx, ty)], *b = *at ? block_copy(*at) : block_new();
    f->saved[i].tx = -1;
    if (!b) return;
    const Cover *sel = within;
    if (sel && cover_none(sel, tx, ty)) { block_free(b); return; }
    f->fn(b->px, TILE, x, y, imin(TILE, canvas->w - x), imin(TILE, canvas->h - y), f->user);
    const u8 *only = sel ? cover_tile(sel, tx, ty) : NULL;
    for (int k = 0; only && k < TILE * TILE; k++) if (only[k] < 255) b->px[k] = mix_pixel(*at ? (*at)->px[k] : 0, b->px[k], only[k] * 257u, false);
    bool any = *at != NULL;
    for (int k = 0; k < TILE * TILE && !any; k++) any = b->px[k] != 0;
    if (!any) { block_free(b); return; }                /* it left nothing where there was nothing */
    f->saved[i] = (Saved){ tx, ty, *at };
    *at = b;
    view_mark(canvas, store, tx, ty);
}

void filter_run(PaintFilter fn, void *user)
{
    stroke_end();
    if (!can_paint(false)) return;
    int n = canvas->tw * canvas->th;
    FilterRun f = { fn, user, mem_alloc((size_t)n * sizeof(Saved)) };
    jobs_for(n, filter_tile, &f);
    SavedVec v = { 0 };
    for (int i = 0; i < n; i++) if (f.saved[i].tx >= 0) vec_push(&v, f.saved[i]);
    mem_free(f.saved);
    bool any = v.n > 0;
    int seen[4];
    if (any) work_lives(canvas, layer, (const int[4]){ 0, 0, canvas->w, canvas->h });
    if (any && layer->shown) { layer_dress_again(canvas, layer, NULL, seen); view_area(canvas, which, seen); }
    work_step_blocks(canvas->id, store, &v);
    if (any) work_changed();
    work_notify(false);
    if (any) work_refit(canvas->id);
}
