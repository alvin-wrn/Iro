#include "doc/part.h"
#include "jobs/jobs.h"

typedef struct { const Store *a, *b; const Cover *c; bool rest; Store *out; } Work;

static bool empty(const Block *b)
{
    for (int i = 0; i < TILE * TILE; i++) if (b->px[i]) return false;
    return true;
}

static void take(int i, void *ctx)
{
    const Work *w = ctx;
    int tx = w->a->x0 + i % w->a->w, ty = w->a->y0 + i / w->a->w;
    Block *b = w->a->at[i];
    const u8 *k = cover_tile(w->c, tx, ty);
    u8 left[TILE];
    if (!b) return;
    if (k == cover_full.v || cover_none(w->c, tx, ty)) {
        if ((k == cover_full.v) != w->rest) w->out->at[i] = block_ref(b);
        return;
    }
    Block *n = block_new();
    if (!n) return;
    for (int y = 0; y < TILE; y++, k += TILE) {
        if (w->rest) for (int x = 0; x < TILE; x++) left[x] = (u8)(255 - k[x]);
        cover_row(n->px + y * TILE, b->px + y * TILE, w->rest ? left : k, TILE);
    }
    if (empty(n)) block_free(n); else w->out->at[i] = n;
}

Store *part_take(const Store *s, const Cover *c, bool rest)
{
    Work w = { .a = s, .c = c, .rest = rest, .out = store_new(s->x0, s->y0, s->w, s->h) };
    jobs_for(s->w * s->h, take, &w);
    return w.out;
}

static void join(int i, void *ctx)
{
    const Work *w = ctx;
    int tx = w->out->x0 + i % w->out->w, ty = w->out->y0 + i / w->out->w;
    Block *a = store_get(w->a, tx, ty), *b = store_get(w->b, tx, ty), *n = a && b ? block_copy(a) : NULL;
    if (n) blend_row(n->px, b->px, TILE * TILE, BLEND_NORMAL, 255);
    w->out->at[i] = n ? n : block_ref(b ? b : a);
}

Store *part_join(const Store *a, const Store *b, int tw, int th)
{
    int x0 = imin(0, imin(a->x0, b->x0)), y0 = imin(0, imin(a->y0, b->y0));
    int x1 = imax(tw, imax(a->x0 + a->w, b->x0 + b->w)), y1 = imax(th, imax(a->y0 + a->h, b->y0 + b->h));
    Work w = { .a = a, .b = b, .out = store_new(x0, y0, x1 - x0, y1 - y0) };
    jobs_for(w.out->w * w.out->h, join, &w);
    return w.out;
}
