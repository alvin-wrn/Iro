/* The tiles on the screen and the miniatures, made again when they are old. */
#include "doc/compose.h"
#include "doc/paint_internal.h"
#include "jobs/jobs.h"

static void mark_tile(const Canvas *c, int tx, int ty)
{
    if (tx >= 0 && ty >= 0 && tx < c->tw && ty < c->th) InterlockedIncrement(&c->surface->tiles[ty * c->tw + tx].rev);
}

void view_mark(Canvas *c, Store *s, int tx, int ty)
{
    mark_tile(c, tx, ty);
    InterlockedIncrement(&c->surface->thumb.rev);
    InterlockedIncrement(&s->thumb.rev);
}

void view_area(const Canvas *c, const int b[4])
{
    for (int y = imax(0, b[1]) / TILE; y < c->th && y * TILE < b[3]; y++) for (int x = imax(0, b[0]) / TILE; x < c->tw && x * TILE < b[2]; x++) mark_tile(c, x, y);
}

static void mark_layer(const Canvas *c, const Layer *l)
{
    if (l->hidden || !l->opacity) return;
    for (int y = 0; y < c->th; y++) for (int x = 0; x < c->tw; x++) for (const Store *s = layer_seen(l); s; s = s->under) if (store_get(s, x, y)) { mark_tile(c, x, y); break; }
}

static bool looks_same(const Layer *a, const Layer *b)
{
    return a->store == b->store && a->shown == b->shown && a->opacity == b->opacity && a->blend == b->blend && a->hidden == b->hidden && layer_mask(a) == layer_mask(b);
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
            for (int t = 0; t < c->surface->n; t++) InterlockedIncrement(&c->surface->tiles[t].rev);
            InterlockedIncrement(&c->surface->thumb.rev);
            continue;
        }
        int head = 0, tail = 0, least = imin(o->layer.n, c->layer.n);
        while (head < least && looks_same(&o->layer.v[head], &c->layer.v[head])) head++;
        while (tail < least - head && looks_same(&o->layer.v[o->layer.n - 1 - tail], &c->layer.v[c->layer.n - 1 - tail])) tail++;
        if (head == o->layer.n && head == c->layer.n) continue;
        for (int t = head; t < o->layer.n - tail; t++) mark_layer(c, &o->layer.v[t]);
        for (int t = head; t < c->layer.n - tail; t++) mark_layer(c, &c->layer.v[t]);
        InterlockedIncrement(&c->surface->thumb.rev);
    }
}

/* With the lock of the tile. */
static void make(const Canvas *c, Tile *t, int tx, int ty, const int box[4])
{
    compose_box(c, tx, ty, box, t->px, true, work->mode, work->print);
    tile_make_levels(t->px, box);
}

void view_box(const Canvas *c, int tx, int ty, const int box[4])
{
    Tile *t = &c->surface->tiles[ty * c->tw + tx];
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
        free(t->px);
        t->px = NULL;
        t->made = rev;
    } else {
        if (!t->px) t->px = malloc(TILE_PIXELS * sizeof(u32));
        if (t->px) { make(r->c, t, tx, ty, whole); t->made = rev; }
    }
    ReleaseSRWLockExclusive(&t->lock);
    work_notify(false);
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
            free(t->px);
            t->px = NULL;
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
