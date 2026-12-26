#include "fx/fx.h"
#include "fx/work.h"
#include "doc/fill.h"
#include "jobs/jobs.h"

#define ROOM (6 << 20)                  /* pixels worked on at once, about: from 16 to 52 bytes each */

static int reach_of(const Fx *f)
{
    if (f->off) return 0;
    switch (f->kind) {
    case FX_BLUR: return fx_blur_reach(f->v[BLUR_RADIUS]);
    case FX_HALO: return fx_halo_reach(f);
    default: return 0;
    }
}

int fx_reach(const Effects *e)
{
    int n = 0;
    for (int i = 0; e && i < e->n; i++) n += reach_of(&e->v[i]);
    return n;
}

bool fx_by_shape(const Effects *e)
{
    for (int i = 0; e && i < e->n; i++) {
        const Fx *f = &e->v[i];
        if (f->off) continue;
        if (f->kind == FX_HALO ? !fx_halo_even(f) : f->kind == FX_FILL && (FillShape)f->v[FILL_SHAPE] != FILL_SOLID && (FillFrame)f->v[FILL_FRAME] == FILL_CONTENT) return true;
    }
    return false;
}

/* It joins with what is under the layer in its own way, so it cannot be in the same pixels. */
static bool by_itself(const Fx *f) { return f->kind == FX_HALO && !f->off && !f->v[HALO_INSIDE] && f->v[HALO_BLEND] != BLEND_NORMAL; }

static bool of_pieces(const Effects *e)
{
    for (int i = 0; e && i < e->n; i++) if (e->v[i].kind == FX_HALO && !e->v[i].off && e->v[i].v[HALO_ISLANDS] != 0 && !fx_halo_even(&e->v[i])) return true;
    return false;
}

static int down(int a) { return a >= 0 ? a / TILE : -((-a + TILE - 1) / TILE); }

typedef struct { const Store *from; Store *to; Piece *p; const int *box; int tx, tw; const float *px; } Run;     /* tx, tw: tiles of a row of them */

static void load(int i, void *ctx)
{
    const Run *r = ctx;
    const Piece *p = r->p;
    for (int y = i * FX_ROWS; y < imin(p->h, (i + 1) * FX_ROWS); y++) {
        float *o = p->px + (size_t)y * (size_t)p->w * 4;
        int cy = p->y + y, ty = down(cy);
        for (int x = 0; x < p->w;) {
            int cx = p->x + x, tx = down(cx), in_ = cx - tx * TILE, n = imin(TILE - in_, p->w - x);
            const Block *b = store_get(r->from, tx, ty);
            if (!b) memset(o + x * 4, 0, (size_t)n * 4 * sizeof *o);
            else {
                const u32 *s = b->px + (cy - ty * TILE) * TILE + in_;
                for (int k = 0; k < n; k++) for (int c = 0; c < 4; c++) o[(x + k) * 4 + c] = (float)(s[k] >> 8 * c & 255) * (1 / 255.f);
            }
            x += n;
        }
    }
}

static void store_tile(int i, void *ctx)
{
    const Run *r = ctx;
    const Piece *p = r->p;
    int tx = r->tx + i % r->tw, ty = down(r->box[1]) + i / r->tw, at = store_index(r->to, tx, ty);
    int x0 = imax(r->box[0], tx * TILE), y0 = imax(r->box[1], ty * TILE), x1 = imin(r->box[2], (tx + 1) * TILE), y1 = imin(r->box[3], (ty + 1) * TILE);
    if (at < 0 || x0 >= x1 || y0 >= y1) return;
    Block *old = r->to->at[at], *b = old && old->refs == 1 ? old : old ? block_copy(old) : block_new();
    if (!b) return;
    u32 any = 0;
    for (int y = y0; y < y1; y++) {
        const float *s = r->px + ((size_t)(y - p->y) * (size_t)p->w + (size_t)(x0 - p->x)) * 4;
        u32 *o = b->px + (y - ty * TILE) * TILE + x0 - tx * TILE;
        for (int x = 0; x < x1 - x0; x++) {
            u32 a = (u32)(fclamp(s[x * 4 + 3], 0, 1) * 255 + .5f), v = a << 24;
            for (int c = 0; c < 3; c++) { u32 k = (u32)(fclamp(s[x * 4 + c], 0, 1) * 255 + .5f); v |= (k < a ? k : a) << 8 * c; }
            o[x] = v;
            any |= v;
        }
    }
    bool whole = x1 - x0 == TILE && y1 - y0 == TILE;
    if (!any && (whole || !old)) { if (b != old) block_free(b); block_free(old); b = NULL; }
    else if (b != old) block_free(old);
    r->to->at[at] = b;
}

/* A band of it, with what is around as far as the effects can see. */
static bool band(const Store *from, const Effects *e, const int shape[4], const Islands *islands, Store *to, const int box[4], int reach, const double page[4])
{
    /* further away from the shape there is nothing, neither to look at nor to be seen */
    int x0 = imin(box[0], imax(box[0] - reach, shape[0] - reach)), y0 = imin(box[1], imax(box[1] - reach, shape[1] - reach));
    int x1 = imax(box[2], imin(box[2] + reach, shape[2] + reach)), y1 = imax(box[3], imin(box[3] + reach, shape[3] + reach));
    Piece p = { .x = x0, .y = y0, .w = x1 - x0, .h = y1 - y0, .islands = islands };
    size_t n = (size_t)p.w * (size_t)p.h;
    p.px = malloc(n * 4 * sizeof *p.px);
    if (!p.px) return false;
    memcpy(p.shape, shape, sizeof p.shape);
    memcpy(p.page, page, sizeof p.page);
    Run r = { from, to, &p, box, down(box[0]), down(box[2] - 1) - down(box[0]) + 1, p.px };
    int tiles = r.tw * (down(box[3] - 1) - down(box[1]) + 1);
    Store *under = to->under;
    bool ok = true;
    jobs_for(FX_JOBS(p.h), load, &r);
    for (int i = 0; i < e->n && ok; i++) {
        const Fx *f = &e->v[i];
        if (f->off) continue;
        switch (f->kind) {
        case FX_BLUR: fx_blur(p.px, p.w, p.h, 4, f->v[BLUR_RADIUS]); break;
        case FX_HALO: {
            float *apart = by_itself(f) ? calloc(n * 4, sizeof *apart) : NULL;
            ok = (apart || !by_itself(f)) && fx_halo(&p, f, apart);
            if (apart && under) {
                Run own = r;
                own.to = under;
                own.px = apart;
                if (ok) jobs_for(tiles, store_tile, &own);
                under = under->under;
            }
            free(apart);
            break;
        }
        case FX_COLOR: fx_color(&p, f); break;
        case FX_LEVELS: fx_levels(&p, f); break;
        case FX_FILL: fx_fill(&p, f); break;
        default: break;
        }
    }
    if (ok) jobs_for(tiles, store_tile, &r);
    free(p.px);
    return ok;
}

static bool part(const Store *from, const Effects *e, const int shape[4], Store *to, const int box[4], const double page[4])
{
    int reach = fx_reach(e), wide = box[2] - box[0] + 2 * reach, tall = imax(TILE, (ROOM / imax(1, wide) - 2 * reach) / TILE * TILE);
    int is[4];
    bool ok = true;
    Islands *islands = of_pieces(e) && store_bounds(from, is) ? islands_new(from, is) : NULL;
    for (int y = box[1]; y < box[3] && ok;) {
        int end = imin(box[3], (down(y) + tall / TILE) * TILE), b[4] = { box[0], y, box[2], end };
        ok = band(from, e, shape, islands, to, b, reach, page);
        y = end;
    }
    islands_free(islands);
    return ok;
}
void fx_update(const Store *from, const Effects *e, const int shape[4], Store *to, const int box[4], const double page[4])
{
    int b[4] = { imax(box[0], to->x0 * TILE), imax(box[1], to->y0 * TILE), imin(box[2], (to->x0 + to->w) * TILE), imin(box[3], (to->y0 + to->h) * TILE) };
    if (b[0] < b[2] && b[1] < b[3]) part(from, e, shape, to, b, page);
}

static Store *room_for(const Effects *e, int x0, int y0, int x1, int y1)
{
    Store *to = store_new(x0, y0, x1 - x0, y1 - y0), *last = to;
    for (int i = 0; i < e->n; i++) if (by_itself(&e->v[i])) {
        last = last->under = store_new(x0, y0, x1 - x0, y1 - y0);
        last->how = (Blend)e->v[i].v[HALO_BLEND];
    }
    return to;
}

Store *fx_render(const Store *from, const Effects *e, int tw, int th, const double page[4])
{
    const double all[4] = { 0, 0, tw * TILE, th * TILE };
    int shape[4], reach = fx_reach(e);
    bool some = store_bounds(from, shape);
    if (!some) shape[0] = shape[1] = shape[2] = shape[3] = 0;
    const int box[4] = { shape[0] - reach, shape[1] - reach, shape[2] + reach, shape[3] + reach };
    Store *to = room_for(e, imin(0, down(box[0])), imin(0, down(box[1])), imax(tw, down(box[2] - 1) + 1), imax(th, down(box[3] - 1) + 1));
    if (some && !part(from, e, shape, to, box, page ? page : all)) { store_free(to); return NULL; }
    return to;
}

Store *fx_part(const Store *from, const Effects *e, const int shape[4], const int box[4], const double page[4])
{
    Store *to = room_for(e, down(box[0]), down(box[1]), down(box[2] - 1) + 1, down(box[3] - 1) + 1);
    if (!part(from, e, shape, to, box, page)) { store_free(to); return NULL; }
    return to;
}
