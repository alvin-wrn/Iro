#include "doc/cover.h"
#include "doc/transform.h"
#include "jobs/jobs.h"

#define N (TILE * TILE)
static u8 none[N];
CoverTile cover_full;

static void ready(void)
{
    static volatile LONG done;
    if (done) return;
    memset(cover_full.v, 255, N);       /* whoever comes at the same time writes the same */
    InterlockedExchange(&done, 1);
}

static CoverTile *tile_ref(CoverTile *t) { if (t && t != &cover_full) InterlockedIncrement(&t->refs); return t; }
static void tile_free(CoverTile *t) { if (t && t != &cover_full && !InterlockedDecrement(&t->refs)) free(t); }

Cover *cover_new(int x0, int y0, int w, int h, bool full)
{
    Cover *c = mem_alloc(sizeof *c);
    ready();
    c->refs = 1;
    c->x0 = x0;
    c->y0 = y0;
    c->w = w;
    c->h = h;
    c->outside = full ? 255 : 0;
    c->at = mem_alloc((size_t)w * (size_t)h * sizeof *c->at);
    thumb_init(&c->thumb);
    for (int i = 0; full && i < w * h; i++) c->at[i] = &cover_full;
    return c;
}

Cover *cover_ref(Cover *c) { if (c) InterlockedIncrement(&c->refs); return c; }

void cover_free(Cover *c)
{
    if (!c || InterlockedDecrement(&c->refs)) return;
    for (int i = 0; i < c->w * c->h; i++) tile_free(c->at[i]);
    mem_free(c->at);
    mem_free(c);
}

Cover *cover_copy(const Cover *c)
{
    Cover *n = cover_new(c->x0, c->y0, c->w, c->h, false);
    n->outside = c->outside;
    for (int i = 0; i < c->w * c->h; i++) n->at[i] = tile_ref(c->at[i]);
    return n;
}

static int place(const Cover *c, int tx, int ty)
{
    tx -= c->x0;
    ty -= c->y0;
    return tx < 0 || ty < 0 || tx >= c->w || ty >= c->h ? -1 : ty * c->w + tx;
}

static CoverTile *get(const Cover *c, int tx, int ty)
{
    int i = place(c, tx, ty);
    return i >= 0 ? c->at[i] : c->outside ? &cover_full : NULL;
}

const u8 *cover_tile(const Cover *c, int tx, int ty) { const CoverTile *t = get(c, tx, ty); return t ? t->v : none; }
bool cover_none(const Cover *c, int tx, int ty) { return !get(c, tx, ty); }
int cover_at(const Cover *c, int x, int y) { return cover_tile(c, x >> 8, y >> 8)[(y & 255) * TILE + (x & 255)]; }

u8 *cover_own(Cover *c, int i)
{
    CoverTile *old = c->at[i];
    if (old && old != &cover_full && old->refs == 1) return old->v;
    CoverTile *t = malloc(sizeof *t);
    if (!t) return NULL;
    t->refs = 1;
    memcpy(t->v, old ? old->v : none, N);
    tile_free(old);
    c->at[i] = t;
    return t->v;
}

u64 cover_bytes(const Cover *c)
{
    u64 n = 0;
    for (int i = 0; c && i < c->w * c->h; i++) n += c->at[i] && c->at[i] != &cover_full ? sizeof(CoverTile) : 0;
    return n;
}

void cover_row(u32 *out, const u32 *px, const u8 *k, int n)
{
    for (int i = 0; i < n; i++) {
        u32 a = (px[i] & 0xFF00FF) * k[i] + 0x800080, b = (px[i] >> 8 & 0xFF00FF) * k[i] + 0x800080;
        out[i] = ((a + (a >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF) | ((b + (b >> 8 & 0xFF00FF)) & 0xFF00FF00);
    }
}

typedef struct { Cover *c; CoverFn fn; void *ctx; } Make;

static void make(int i, void *ctx)
{
    const Make *m = ctx;
    Cover *c = m->c;
    CoverTile *t = malloc(sizeof *t);
    if (!t) return;
    t->refs = 1;
    int all = m->fn(t->v, c->x0 + i % c->w, c->y0 + i / c->w, m->ctx);
    if (all < 0 && (t->v[0] == 0 || t->v[0] == 255) && !memcmp(t->v, t->v + 1, N - 1)) all = t->v[0];
    if (all < 0) { c->at[i] = t; return; }
    free(t);
    c->at[i] = all ? &cover_full : NULL;
}

Cover *cover_make(int x0, int y0, int w, int h, bool outside, CoverFn fn, void *ctx)
{
    Make m = { cover_new(x0, y0, w, h, false), fn, ctx };
    m.c->outside = outside ? 255 : 0;
    jobs_for(w * h, make, &m);
    return m.c;
}

bool cover_bounds(const Cover *c, int b[4])
{
    b[0] = b[1] = 1 << 30;
    b[2] = b[3] = -(1 << 30);
    for (int i = 0; i < c->w * c->h; i++) {
        const CoverTile *t = c->at[i];
        int ox = (c->x0 + i % c->w) * TILE, oy = (c->y0 + i / c->w) * TILE;
        if (!t || (ox >= b[0] && oy >= b[1] && ox + TILE <= b[2] && oy + TILE <= b[3])) continue;
        for (int y = 0; y < TILE; y++) {
            const u8 *v = t->v + y * TILE;
            int l = 0, r = TILE;
            while (l < TILE && !v[l]) l++;
            if (l == TILE) continue;
            while (!v[r - 1]) r--;
            b[0] = imin(b[0], ox + l); b[2] = imax(b[2], ox + r);
            b[1] = imin(b[1], oy + y); b[3] = imax(b[3], oy + y + 1);
        }
    }
    return b[2] > b[0];
}

static int turned(u8 *v, int tx, int ty, void *ctx)
{
    const CoverTile *t = get(ctx, tx, ty);
    if (!t || t == &cover_full) return t ? 0 : 255;
    for (int i = 0; i < N; i++) v[i] = (u8)(255 - t->v[i]);
    return -1;
}

Cover *cover_not(const Cover *c) { return cover_make(c->x0, c->y0, c->w, c->h, !c->outside, turned, (void *)c); }

typedef struct { const Cover *from; Affine back; bool smooth, straight; } Moving;      /* straight: moved by whole pixels */

static int moved(u8 *v, int tx, int ty, void *ctx)
{
    const Moving *w = ctx;
    const double *m = w->back.m;
    double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
    for (int q = 0; q < 4; q++) {
        double x = (tx + (q & 1)) * (double)TILE, y = (ty + (q >> 1)) * (double)TILE, a, b;
        if (!affine_at(m, x, y, &a, &b)) { x0 = y0 = -1e18; x1 = y1 = 1e18; continue; }
        x0 = fmin(x0, a); x1 = fmax(x1, a);
        y0 = fmin(y0, b); y1 = fmax(y1, b);
    }
    /* most come from tiles that are all the same */
    const Cover *f = w->from;
    int ax = iclamp((int)floor(fmax(x0 - 1, -1e8) / TILE), f->x0 - 1, f->x0 + f->w), bx = iclamp((int)floor(fmin(x1 + 1, 1e8) / TILE), f->x0 - 1, f->x0 + f->w);
    int ay = iclamp((int)floor(fmax(y0 - 1, -1e8) / TILE), f->y0 - 1, f->y0 + f->h), by = iclamp((int)floor(fmin(y1 + 1, 1e8) / TILE), f->y0 - 1, f->y0 + f->h);
    const CoverTile *first = get(f, ax, ay);
    bool same = !first || first == &cover_full;
    for (int y = ay; y <= by && same; y++) for (int x = ax; x <= bx && same; x++) same = get(f, x, y) == first;
    if (same) return first ? 255 : 0;
    if (w->straight) {
        int fx = tx * TILE + (int)m[2], fy = ty * TILE + (int)m[5], cut = TILE - (fx & 255);
        for (int y = 0; y < TILE; y++) {
            int row = ((fy + y) & 255) * TILE;
            memcpy(v + y * TILE, cover_tile(f, fx >> 8, (fy + y) >> 8) + row + (fx & 255), (size_t)cut);
            if (cut < TILE) memcpy(v + y * TILE + cut, cover_tile(f, (fx >> 8) + 1, (fy + y) >> 8) + row, (size_t)(TILE - cut));
        }
        return -1;
    }
    for (int y = 0; y < TILE; y++) for (int x = 0; x < TILE; x++) {
        double px = tx * (double)TILE + x + .5, py = ty * (double)TILE + y + .5, a, b;
        if (!affine_at(m, px, py, &a, &b)) a = b = -1e8;
        a = fmax(-1e8, fmin(1e8, a));
        b = fmax(-1e8, fmin(1e8, b));
        if (!w->smooth) { v[y * TILE + x] = (u8)cover_at(f, (int)floor(a), (int)floor(b)); continue; }
        a -= .5;
        b -= .5;
        int ia = (int)floor(a), ib = (int)floor(b);
        double fa = a - ia, fb = b - ib;
        v[y * TILE + x] = (u8)((cover_at(f, ia, ib) * (1 - fa) + cover_at(f, ia + 1, ib) * fa) * (1 - fb) + (cover_at(f, ia, ib + 1) * (1 - fa) + cover_at(f, ia + 1, ib + 1) * fa) * fb + .5);
    }
    return -1;
}

Cover *cover_move(const Cover *c, const double m[static 9], bool smooth, int tw, int th)
{
    if (!c) return NULL;
    Moving w = { .from = c, .smooth = smooth };
    Affine a;
    memcpy(a.m, m, sizeof a.m);
    if (!affine_invert(&a, &w.back)) return cover_new(0, 0, tw, th, false);
    w.straight = !affine_bends(m) && m[0] == 1 && m[4] == 1 && !m[1] && !m[3] && m[2] == floor(m[2]) && m[5] == floor(m[5]);
    double x0 = 0, y0 = 0, x1 = tw, y1 = th;
    for (int q = 0; q < 4; q++) {
        double x = (c->x0 + (q & 1) * c->w) * (double)TILE, y = (c->y0 + (q >> 1) * c->h) * (double)TILE, u, v;
        if (!affine_at(m, x, y, &u, &v)) { u = q & 1 ? 1e6 : -1e6; v = q >> 1 ? 1e6 : -1e6; }
        u /= TILE;
        v /= TILE;
        x0 = fmin(x0, u); x1 = fmax(x1, u);
        y0 = fmin(y0, v); y1 = fmax(y1, v);
    }
    const double most = 2. * CANVAS_MOST / TILE;
    int ix = (int)floor(fmax(x0, -most)), iy = (int)floor(fmax(y0, -most));
    return cover_make(ix, iy, (int)ceil(fmin(x1, most)) - ix, (int)ceil(fmin(y1, most)) - iy, c->outside != 0, moved, &w);
}
