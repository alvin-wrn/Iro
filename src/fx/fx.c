#include "fx/fx.h"
#include "fx/work.h"
#include "jobs/jobs.h"

#define ROOM (8 << 20)                  /* pixels worked on at once, about: 24 bytes each */

static int reach_of(const Fx *f)
{
    if (f->off) return 0;
    switch (f->kind) {
    case FX_BLUR: return fx_blur_reach(f->v[BLUR_RADIUS]);
    case FX_SHADOW: return (int)ceilf(f->v[SHADOW_DISTANCE] + f->v[SHADOW_GROW]) + 1 + fx_blur_reach(f->v[SHADOW_BLUR] / 2);
    case FX_GLOW: return (int)ceilf(f->v[GLOW_GROW]) + 1 + fx_blur_reach(f->v[GLOW_SIZE] / 2);
    case FX_OUTLINE: return (int)ceilf(f->v[OUTLINE_WIDTH]) + 1;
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
    for (int i = 0; e && i < e->n; i++) if (e->v[i].kind == FX_GLOW && !e->v[i].off && (e->v[i].v[GLOW_FADE] > 0 || e->v[i].v[GLOW_ALONG] != 0)) return true;
    return false;
}

static int down(int a) { return a >= 0 ? a / TILE : -((-a + TILE - 1) / TILE); }

typedef struct { const Store *from; Store *to; Piece *p; const int *box; int tx, tw; } Run;     /* tx, tw: tiles of a row of them */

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
        const float *s = p->px + ((size_t)(y - p->y) * (size_t)p->w + (size_t)(x0 - p->x)) * 4;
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
static bool band(const Store *from, const Effects *e, const int shape[4], Store *to, const int box[4], int reach)
{
    Piece p = { .x = box[0] - reach, .y = box[1] - reach, .w = box[2] - box[0] + 2 * reach, .h = box[3] - box[1] + 2 * reach };
    size_t n = (size_t)p.w * (size_t)p.h;
    bool masks = false;
    for (int i = 0; i < e->n; i++) masks |= !e->v[i].off && (e->v[i].kind == FX_SHADOW || e->v[i].kind == FX_GLOW || e->v[i].kind == FX_OUTLINE);
    float *mask = masks ? malloc(n * 2 * sizeof *mask) : NULL;
    p.px = malloc(n * 4 * sizeof *p.px);
    if (!p.px || (masks && !mask)) { free(p.px); free(mask); return false; }
    p.mask = mask;
    p.more = mask ? mask + n : NULL;
    memcpy(p.shape, shape, sizeof p.shape);
    Run r = { from, to, &p, box, down(box[0]), down(box[2] - 1) - down(box[0]) + 1 };
    jobs_for(FX_JOBS(p.h), load, &r);
    for (int i = 0; i < e->n; i++) {
        const Fx *f = &e->v[i];
        if (f->off) continue;
        switch (f->kind) {
        case FX_BLUR: fx_blur(p.px, p.w, p.h, 4, f->v[BLUR_RADIUS]); break;
        case FX_SHADOW: fx_shadow(&p, f); break;
        case FX_GLOW: fx_glow(&p, f); break;
        case FX_OUTLINE: fx_outline(&p, f); break;
        case FX_COLOR: fx_color(&p, f); break;
        case FX_LEVELS: fx_levels(&p, f); break;
        default: break;
        }
    }
    jobs_for(r.tw * (down(box[3] - 1) - down(box[1]) + 1), store_tile, &r);
    free(p.px);
    free(mask);
    return true;
}

static bool part(const Store *from, const Effects *e, const int shape[4], Store *to, const int box[4])
{
    int reach = fx_reach(e), wide = box[2] - box[0] + 2 * reach, tall = imax(TILE, (ROOM / imax(1, wide) - 2 * reach) / TILE * TILE);
    bool ok = true;
    for (int y = box[1]; y < box[3] && ok;) {
        int end = imin(box[3], (down(y) + tall / TILE) * TILE), b[4] = { box[0], y, box[2], end };
        ok = band(from, e, shape, to, b, reach);
        y = end;
    }
    return ok;
}

void fx_update(const Store *from, const Effects *e, const int shape[4], Store *to, const int box[4])
{
    int b[4] = { imax(box[0], to->x0 * TILE), imax(box[1], to->y0 * TILE), imin(box[2], (to->x0 + to->w) * TILE), imin(box[3], (to->y0 + to->h) * TILE) };
    if (b[0] < b[2] && b[1] < b[3]) part(from, e, shape, to, b);
}

Store *fx_render(const Store *from, const Effects *e, int tw, int th)
{
    int shape[4], reach = fx_reach(e);
    if (!store_bounds(from, shape)) return store_new(0, 0, tw, th);
    const int box[4] = { shape[0] - reach, shape[1] - reach, shape[2] + reach, shape[3] + reach };
    int x0 = imin(0, down(box[0])), y0 = imin(0, down(box[1])), x1 = imax(tw, down(box[2] - 1) + 1), y1 = imax(th, down(box[3] - 1) + 1);
    Store *to = store_new(x0, y0, x1 - x0, y1 - y0);
    if (!part(from, e, shape, to, box)) { store_free(to); return NULL; }
    return to;
}
