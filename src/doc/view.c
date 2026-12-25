/* The tiles on the screen and the miniatures, made again when they are old. */
#include "doc/compose.h"
#include "doc/paint_internal.h"
#include "jobs/jobs.h"

static bool hurry;              /* something is being dragged */
static int rough;               /* there may be tiles made in a hurry */

static void touched(const Canvas *c, Tile *t, int layer)
{
    if (layer < t->under_n) t->under_n = 0;
    if (layer >= c->layer.n - t->over_n) t->over_n = 0;
}

/* What changed is in the layer in that place, or over it. */
static void mark_tile(const Canvas *c, int layer, int tx, int ty)
{
    if (tx < 0 || ty < 0 || tx >= c->tw || ty >= c->th) return;
    Tile *t = &c->surface->tiles[ty * c->tw + tx];
    touched(c, t, layer);
    InterlockedIncrement(&t->rev);
}

void view_mark(Canvas *c, Store *s, int tx, int ty)
{
    int k = 0;
    while (k < c->layer.n && c->layer.v[k].store != s) k++;
    mark_tile(c, k < c->layer.n ? k : 0, tx, ty);
    InterlockedIncrement(&c->surface->thumb.rev);
    InterlockedIncrement(&s->thumb.rev);
}

void view_area(const Canvas *c, int layer, const int b[4])
{
    for (int y = imax(0, b[1]) / TILE; y < c->th && y * TILE < b[3]; y++) for (int x = imax(0, b[0]) / TILE; x < c->tw && x * TILE < b[2]; x++) mark_tile(c, layer, x, y);
}

static void mark_layer(const Canvas *c, int at, const Layer *l)
{
    if (layer_unseen(l) || !l->opacity) return;
    for (int y = 0; y < c->th; y++) for (int x = 0; x < c->tw; x++) for (const Store *s = layer_seen(l); s; s = s->under) if (store_get(s, x, y)) { mark_tile(c, at, x, y); break; }
}

static bool looks_same(const Layer *a, const Layer *b)
{
    return a->store == b->store && a->shown == b->shown && a->opacity == b->opacity && a->blend == b->blend && layer_unseen(a) == layer_unseen(b) && layer_mask(a) == layer_mask(b);
}

void view_mark_changes(const Project *old, const Project *now)
{
    bool all = old->mode != now->mode || old->print != now->print;
    for (int i = 0; i < now->canvas.n; i++) {
        const Canvas *c = now->canvas.v[i];
        int k = project_find(old, c->id);
        const Canvas *o = k < 0 ? NULL : old->canvas.v[k];
        if (!all && (!o || o == c || o->surface != c->surface)) continue;
        if (all || o->paper != c->paper) {
            for (int t = 0; t < c->surface->n; t++) { InterlockedIncrement(&c->surface->tiles[t].rev); c->surface->tiles[t].under_n = c->surface->tiles[t].over_n = 0; }
            InterlockedIncrement(&c->surface->thumb.rev);
            continue;
        }
        int head = 0, tail = 0, least = imin(o->layer.n, c->layer.n);
        while (head < least && looks_same(&o->layer.v[head], &c->layer.v[head])) head++;
        while (tail < least - head && looks_same(&o->layer.v[o->layer.n - 1 - tail], &c->layer.v[c->layer.n - 1 - tail])) tail++;
        if (head == o->layer.n && head == c->layer.n) continue;
        /* from there on they may not even be in the same places */
        for (int t = 0; t < c->surface->n; t++) {
            Tile *w = &c->surface->tiles[t];
            if (w->under_n > head) w->under_n = 0;
            if (w->over_n > tail) w->over_n = 0;
        }
        for (int t = head; t < o->layer.n - tail; t++) mark_layer(c, head, &o->layer.v[t]);
        for (int t = head; t < c->layer.n - tail; t++) mark_layer(c, head, &c->layer.v[t]);
        InterlockedIncrement(&c->surface->thumb.rev);
    }
}

static void copy_box(u32 *to, const u32 *from, const int b[4])
{
    for (int y = b[1]; y < b[3]; y++) memcpy(to + y * TILE + b[0], from + y * TILE + b[0], (size_t)(b[2] - b[0]) * sizeof *to);
}

#define ENOUGH 8                /* with fewer layers under it, it is not worth the memory */

/* What is under the active layer, ready, when there is a lot of it. Returns how many layers are in it. */
static int prepare(const Canvas *c, Tile *t, int tx, int ty)
{
    static const int whole[4] = { 0, 0, TILE, TILE };
    int to = c->active, from = t->under_n <= to ? t->under_n : 0, some = 0;
    for (int i = from; i < to && some < ENOUGH; i++) some += !layer_unseen(&c->layer.v[i]) && c->layer.v[i].opacity && store_get(layer_seen(&c->layer.v[i]), tx, ty);
    if (some < ENOUGH) return from;
    if (!t->under && !(t->under = malloc(TILE * TILE * sizeof *t->under))) return t->under_n = 0;
    for (int i = 0; !from && i < TILE * TILE; i++) t->under[i] = c->paper;
    compose_some(c, from, to, tx, ty, whole, t->under);
    return t->under_n = to;
}

/* The same with those over the active one, down to the first that needs to know what it is on. Returns where they begin. */
static int prepare_over(const Canvas *c, Tile *t, int tx, int ty, int from)
{
    int n = c->layer.n, lo = n, least = imax(c->active + 1, from), some = 0;
    for (; lo > least; lo--) {
        const Layer *l = &c->layer.v[lo - 1];
        if (layer_unseen(l) || !l->opacity) continue;
        if (!compose_can_gather(l, c->paper >> 24 == 255)) break;
        some += store_get(layer_seen(l), tx, ty) != NULL;
    }
    if (some < ENOUGH) return n;
    if (t->over_n == n - lo) return lo;
    if (!t->over && !(t->over = malloc(TILE * TILE * 2 * sizeof *t->over))) { t->over_n = 0; return n; }
    compose_gather(c, lo, n, tx, ty, t->over, t->over + TILE * TILE);
    t->over_n = n - lo;
    return lo;
}

/* With the lock of the tile. */
static void make(const Canvas *c, Tile *t, int tx, int ty, const int box[4])
{
    int from = prepare(c, t, tx, ty), to = hurry ? prepare_over(c, t, tx, ty, from) : c->layer.n;
    if (from || to < c->layer.n) {
        if (from) copy_box(t->px, t->under, box);
        else for (int y = box[1]; y < box[3]; y++) for (int x = box[0]; x < box[2]; x++) t->px[y * TILE + x] = c->paper;
        compose_some(c, from, to, tx, ty, box, t->px);
        for (int y = box[1], at = y * TILE + box[0]; y < box[3]; y++, at += TILE) {
            if (to < c->layer.n) compose_apply(t->px + at, t->over + at, t->over + TILE * TILE + at, box[2] - box[0]);
            color_mode_row(t->px + at, box[2] - box[0], work->mode, work->print);
        }
    } else compose_box(c, tx, ty, box, t->px, true, work->mode, work->print);
    if (to < c->layer.n) { t->rough = true; InterlockedExchange((volatile LONG *)&rough, 1); }
    else if (box[2] - box[0] == TILE && box[3] - box[1] == TILE) t->rough = false;
    tile_make_levels(t->px, box);
}

static void drop(Tile *t)
{
    free(t->px);
    free(t->under);
    free(t->over);
    t->px = t->under = t->over = NULL;
    t->under_n = t->over_n = 0;
    t->rough = false;
}

void view_box(const Canvas *c, int layer, int tx, int ty, const int box[4])
{
    Tile *t = &c->surface->tiles[ty * c->tw + tx];
    touched(c, t, layer);
    if (!t->want || !t->px || t->rev != t->made) { InterlockedIncrement(&t->rev); return; }
    AcquireSRWLockExclusive(&t->lock);
    make(c, t, tx, ty, box);
    t->made = InterlockedIncrement(&t->rev);
    ReleaseSRWLockExclusive(&t->lock);
}

typedef VEC(int) Tiles;
typedef struct { const Canvas *c; Tiles todo; } Run;

static void refresh_tile(int i, void *ctx)
{
    static const int whole[4] = { 0, 0, TILE, TILE };
    const Run *r = ctx;
    int at = r->todo.v[i], tx = at % r->c->tw, ty = at / r->c->tw;
    Tile *t = &r->c->surface->tiles[at];
    LONG rev = t->rev;
    AcquireSRWLockExclusive(&t->lock);
    if (compose_empty(r->c, tx, ty)) {
        drop(t);
        t->made = rev;
    } else {
        if (!t->px) t->px = malloc(TILE_PIXELS * sizeof(u32));
        if (t->px) { make(r->c, t, tx, ty, whole); t->made = rev; }
    }
    ReleaseSRWLockExclusive(&t->lock);
    work_notify(false);
}

void view_hurry(bool on) { hurry = on; }
bool view_is_rough(void) { return rough != 0; }

static void settle_tile(int i, void *ctx)
{
    static const int whole[4] = { 0, 0, TILE, TILE };
    const Run *r = ctx;
    int at = r->todo.v[i];
    Tile *t = &r->c->surface->tiles[at];
    if (work_waiting()) { InterlockedExchange((volatile LONG *)&rough, 1); return; }        /* it goes on: later */
    AcquireSRWLockExclusive(&t->lock);
    make(r->c, t, at % r->c->tw, at / r->c->tw, whole);
    t->made = InterlockedIncrement(&t->rev);
    ReleaseSRWLockExclusive(&t->lock);
    work_notify(false);
}

void view_settle(void)
{
    rough = 0;
    hurry = false;
    if (!work) return;
    const Canvas *c = work->canvas.v[work->active];
    Run r = { c, { 0 } };
    for (int k = 0; k < c->surface->n; k++) {
        const Tile *t = &c->surface->tiles[k];
        if (t->rough && t->want && t->px && t->rev == t->made) vec_push(&r.todo, k);
    }
    jobs_for(r.todo.n, settle_tile, &r);
    vec_free(&r.todo);
}

static void refresh_thumb(Thumb *t, const Canvas *c, const Store *s, const Cover *m)
{
    if (!t->want || t->made == t->rev) return;
    u32 px[THUMB * THUMB];
    LONG rev = t->rev;
    if (m) compose_mask_thumb(c, m, px); else if (s) compose_layer_thumb(c, s, px); else compose_thumb(c, px, work->mode, work->print);
    AcquireSRWLockExclusive(&t->lock);
    memcpy(t->px, px, sizeof px);
    t->made = rev;
    ReleaseSRWLockExclusive(&t->lock);
    work_notify(false);
}

void view_refresh(bool thumbs)
{
    if (!work) return;
    if (work->mode == CM_CMYK) print_prepare(work->print);
    for (int i = 0; i < work->canvas.n; i++) {
        Canvas *c = work->canvas.v[i];
        Run r = { c, { 0 } };
        for (int k = 0; k < c->surface->n; k++) {
            Tile *t = &c->surface->tiles[k];
            if (i == work->active && t->want) { if (t->rev != t->made) vec_push(&r.todo, k); continue; }
            if (!t->px) continue;
            AcquireSRWLockExclusive(&t->lock);          /* out of view: not kept */
            drop(t);
            t->made = t->rev - 1;
            ReleaseSRWLockExclusive(&t->lock);
        }
        jobs_for(r.todo.n, refresh_tile, &r);
        vec_free(&r.todo);
        if (!thumbs) continue;
        refresh_thumb(&c->surface->thumb, c, NULL, NULL);
        for (int k = 0; i == work->active && k < c->layer.n; k++) {
            const Layer *l = &c->layer.v[k];
            refresh_thumb(&l->store->thumb, c, l->store, NULL);
            if (l->mask) refresh_thumb(&l->mask->thumb, c, NULL, l->mask);
        }
    }
}
