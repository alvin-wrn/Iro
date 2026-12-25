#include "doc/select.h"
#include "doc/compose.h"
#include "fx/work.h"
#include "gfx/raster.h"
#include "jobs/jobs.h"

static bool blank(const Cover *c) { int b[4]; return !cover_bounds(c, b); }

/* ---- shapes ---- */

static int shape(u8 *v, int tx, int ty, void *ctx)
{
    memset(v, 0, TILE * TILE);
    raster_fill(ctx, 1, 1, (float)(-tx * TILE), (float)(-ty * TILE), (Mask){ v, TILE, TILE, TILE });
    return -1;
}

static Cover *from_path(const Canvas *c, const Selection *s)
{
    Path p = { 0 };
    path_reset(&p, .1f);
    float x0 = (float)fmin(s->box[0], s->box[2]), y0 = (float)fmin(s->box[1], s->box[3]), x1 = (float)fmax(s->box[0], s->box[2]), y1 = (float)fmax(s->box[1], s->box[3]);
    if (s->kind == SELECT_RECT) {
        path_move(&p, x0, y0);
        path_line(&p, x1, y0);
        path_line(&p, x1, y1);
        path_line(&p, x0, y1);
    } else if (s->kind == SELECT_ELLIPSE) {
        float rx = (x1 - x0) / 2, ry = (y1 - y0) / 2;
        path_move(&p, x0, y0 + ry);
        path_arc(&p, rx, ry, 0, false, true, x1, y0 + ry);
        path_arc(&p, rx, ry, 0, false, true, x0, y0 + ry);
    } else for (int i = 0; i < s->pt.n; i++) if (i) path_line(&p, s->pt.v[i].x, s->pt.v[i].y); else path_move(&p, s->pt.v[i].x, s->pt.v[i].y);
    path_close(&p);
    Cover *m = cover_make(0, 0, c->tw, c->th, false, shape, &p);
    path_free(&p);
    return m;
}

/* ---- by colour ---- */

enum { NO, LIKE, TAKEN };
typedef struct { const Canvas *c; const Selection *s; u8 *hit; u32 seed; int far_; } Wand;

static void pixels(const Wand *w, int tx, int ty, u32 *px)
{
    static const int whole[4] = { 0, 0, TILE, TILE };
    const Block *b = w->s->all ? NULL : store_get(layer_seen(canvas_layer(w->c)), tx, ty);
    if (w->s->all) compose_box(w->c, tx, ty, whole, px, true, CM_RGB, PRINT_COATED);
    else if (b) memcpy(px, b->px, sizeof b->px);
    else memset(px, 0, sizeof b->px);
}

static bool alike(const Wand *w, u32 p)
{
    for (int k = 0; k < 32; k += 8) if (abs((int)(p >> k & 255) - (int)(w->seed >> k & 255)) > w->far_) return false;
    return true;
}

static void compare(int i, void *ctx)
{
    const Wand *w = ctx;
    int tx = i % w->c->tw, ty = i / w->c->tw;
    u32 *px = mem_alloc(TILE * TILE * sizeof *px);
    pixels(w, tx, ty, px);
    for (int y = 0; y < imin(TILE, w->c->h - ty * TILE); y++) {
        u8 *o = w->hit + (size_t)(ty * TILE + y) * (size_t)w->c->w + tx * TILE;
        for (int x = 0; x < imin(TILE, w->c->w - tx * TILE); x++) o[x] = alike(w, px[y * TILE + x]) ? w->s->touching ? LIKE : TAKEN : NO;
    }
    mem_free(px);
}

/* What can be reached from there, line by line. */
static void reach(const Wand *w, int x, int y)
{
    typedef struct { int x, y; } At;
    VEC(At) todo = { 0 };
    int wide = w->c->w, high = w->c->h;
    vec_push(&todo, ((At){ x, y }));
    while (todo.n) {
        At a = todo.v[--todo.n];
        u8 *row = w->hit + (size_t)a.y * (size_t)wide;
        if (row[a.x] != LIKE) continue;
        int l = a.x, r = a.x;
        while (l > 0 && row[l - 1] == LIKE) l--;
        while (r + 1 < wide && row[r + 1] == LIKE) r++;
        memset(row + l, TAKEN, (size_t)(r - l + 1));
        for (int k = -1; k <= 1; k += 2) {
            if (a.y + k < 0 || a.y + k >= high) continue;
            const u8 *next = w->hit + (size_t)(a.y + k) * (size_t)wide;
            for (int i = l; i <= r; i++) if (next[i] == LIKE && (i == l || next[i - 1] != LIKE)) vec_push(&todo, ((At){ i, a.y + k }));
        }
    }
    vec_free(&todo);
}

static int taken(u8 *v, int tx, int ty, void *ctx)
{
    const Wand *w = ctx;
    int wide = w->c->w, high = w->c->h;
    memset(v, 0, TILE * TILE);
    for (int y = 0; y < imin(TILE, high - ty * TILE); y++) for (int x = 0; x < imin(TILE, wide - tx * TILE); x++) {
        int px = tx * TILE + x, py = ty * TILE + y, sum = 0;
        if (w->hit[(size_t)py * (size_t)wide + (size_t)px] == TAKEN) { v[y * TILE + x] = 255; continue; }
        /* its edge is soft: those beside are taken in part */
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
            int qx = px + i, qy = py + j;
            if (qx < 0 || qy < 0 || qx >= wide || qy >= high || w->hit[(size_t)qy * (size_t)wide + (size_t)qx] != TAKEN) continue;
            sum += (2 - abs(i)) * (2 - abs(j));
        }
        v[y * TILE + x] = (u8)(sum * 255 / 16);
    }
    return -1;
}

static Cover *wand(const Canvas *c, const Selection *s)
{
    int x = (int)floor(s->box[0]), y = (int)floor(s->box[1]);
    if (x < 0 || y < 0 || x >= c->w || y >= c->h) return cover_new(0, 0, c->tw, c->th, false);
    Wand w = { .c = c, .s = s, .hit = malloc((size_t)c->w * (size_t)c->h), .far_ = iclamp((int)s->by, 0, 255) };
    if (!w.hit) return cover_new(0, 0, c->tw, c->th, false);
    u32 *px = mem_alloc(TILE * TILE * sizeof *px);
    pixels(&w, x / TILE, y / TILE, px);
    w.seed = px[y % TILE * TILE + x % TILE];
    mem_free(px);
    jobs_for(c->tw * c->th, compare, &w);
    if (s->touching) reach(&w, x, y);
    Cover *m = cover_make(0, 0, c->tw, c->th, false, taken, &w);
    free(w.hit);
    return m;
}

static int drawn(u8 *v, int tx, int ty, void *ctx)
{
    const Block *b = store_get(ctx, tx, ty);
    if (!b) return 0;
    for (int i = 0; i < TILE * TILE; i++) v[i] = (u8)(b->px[i] >> 24);
    return -1;
}

/* ---- its edge ---- */

typedef struct { const Canvas *c; const Cover *from; float *p; int x, y, w, h; bool turn; } Edge;

/* Past the canvas goes on what there is at its side, so that nothing happens there. */
static void read_edge(int i, void *ctx)
{
    const Edge *e = ctx;
    for (int y = i * FX_ROWS; y < imin(e->h, (i + 1) * FX_ROWS); y++) for (int x = 0; x < e->w; x++) {
        float v = (float)cover_at(e->from, iclamp(e->x + x, 0, e->c->w - 1), iclamp(e->y + y, 0, e->c->h - 1)) / 255;
        e->p[(size_t)y * (size_t)e->w + (size_t)x] = e->turn ? 1 - v : v;
    }
}

static int write_edge(u8 *v, int tx, int ty, void *ctx)
{
    const Edge *e = ctx;
    memset(v, 0, TILE * TILE);
    int x0 = imax(0, tx * TILE), y0 = imax(0, ty * TILE), x1 = imin(e->c->w, (tx + 1) * TILE), y1 = imin(e->c->h, (ty + 1) * TILE);
    x0 = imax(x0, e->x); y0 = imax(y0, e->y);
    x1 = imin(x1, e->x + e->w); y1 = imin(y1, e->y + e->h);
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
        float p = e->p[(size_t)(y - e->y) * (size_t)e->w + (size_t)(x - e->x)];
        v[(y - ty * TILE) * TILE + x - tx * TILE] = (u8)(fclamp(e->turn ? 1 - p : p, 0, 1) * 255 + .5f);
    }
    return -1;
}

static Cover *edged(const Canvas *c, const Cover *from, double feather, double grow)
{
    int box[4], reach = 2 + (int)ceil(fabs(grow)) + fx_blur_reach((float)feather);
    if (!cover_bounds(from, box)) return NULL;
    Edge e = { .c = c, .from = from, .x = box[0] - reach, .y = box[1] - reach, .w = box[2] - box[0] + 2 * reach, .h = box[3] - box[1] + 2 * reach, .turn = grow < 0 };
    size_t n = (size_t)e.w * (size_t)e.h;
    float *more = grow ? malloc(n * sizeof *more) : NULL;
    e.p = malloc(n * sizeof *e.p);
    if (!e.p || (grow && !more)) { free(e.p); free(more); return cover_copy(from); }
    jobs_for(FX_JOBS(e.h), read_edge, &e);
    if (grow) { fx_grow(e.p, more, e.w, e.h, (float)fabs(grow)); free(e.p); e.p = more; }
    fx_blur(e.p, e.w, e.h, 1, (float)feather);
    Cover *m = cover_make(0, 0, c->tw, c->th, false, write_edge, &e);
    free(e.p);
    return m;
}

/* ---- together ---- */

typedef struct { const Cover *a, *b; SelectWay way; } Both;

static int join(u8 *v, int tx, int ty, void *ctx)
{
    const Both *t = ctx;
    const u8 *a = cover_tile(t->a, tx, ty), *b = cover_tile(t->b, tx, ty);
    for (int i = 0; i < TILE * TILE; i++) {
        int x = a[i], y = b[i];
        v[i] = (u8)(t->way == WAY_ADD ? x + y - (x * y + 127) / 255 : t->way == WAY_TAKE ? (x * (255 - y) + 127) / 255 : (x * y + 127) / 255);
    }
    return -1;
}

typedef struct { const Canvas *c; const Cover *from; } Inside;

/* Nothing is selected past the canvas. */
static int inside(u8 *v, int tx, int ty, void *ctx)
{
    const Inside *t = ctx;
    int w = t->c->w - tx * TILE, h = t->c->h - ty * TILE;
    const u8 *from = cover_tile(t->from, tx, ty);
    if (w >= TILE && h >= TILE && from == cover_full.v) return 255;
    for (int y = 0; y < TILE; y++) for (int x = 0; x < TILE; x++) v[y * TILE + x] = x < w && y < h ? from[y * TILE + x] : 0;
    return -1;
}

Cover *select_make(const Canvas *c, const Cover *old, const Selection *s)
{
    Cover *m = NULL, *all = cover_new(0, 0, c->tw, c->th, true);
    switch (s->kind) {
    case SELECT_NONE: break;
    case SELECT_ALL: m = cover_ref(all); break;
    case SELECT_INVERT: m = old ? cover_not(old) : NULL; break;
    case SELECT_RECT: case SELECT_ELLIPSE: case SELECT_LASSO: m = from_path(c, s); break;
    case SELECT_WAND: m = wand(c, s); break;
    case SELECT_LAYER: m = cover_make(0, 0, c->tw, c->th, false, drawn, layer_seen(canvas_layer(c))); break;
    case SELECT_GROW: m = old ? edged(c, old, 0, s->by) : NULL; break;
    case SELECT_FEATHER: m = old ? edged(c, old, s->by, 0) : NULL; break;
    case SELECT_SHIFT: m = cover_move(old, (const double[6]){ 1, 0, s->box[0], 0, 1, s->box[1] }, false, c->tw, c->th); break;
    }
    if (m && s->feather > 0 && s->kind >= SELECT_RECT && s->kind <= SELECT_LAYER) { Cover *f = edged(c, m, s->feather, 0); cover_free(m); m = f; }
    bool joins = s->kind >= SELECT_RECT && s->kind <= SELECT_LAYER && s->way != WAY_NEW;
    if (joins && !(s->way == WAY_ADD && !old)) {
        /* without a selection everything is: something can be taken from it */
        Cover *nothing = m ? NULL : cover_new(0, 0, c->tw, c->th, false);
        Both b = { old ? old : all, m ? m : nothing, s->way };
        Cover *both = cover_make(0, 0, c->tw, c->th, false, join, &b);
        cover_free(m);
        cover_free(nothing);
        m = both;
    }
    cover_free(all);
    if (!m) return NULL;
    Cover *cut = cover_make(0, 0, c->tw, c->th, false, inside, &(Inside){ c, m });
    cover_free(m);
    if (!blank(cut)) return cut;
    cover_free(cut);
    return NULL;
}
