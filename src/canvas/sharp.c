#include "canvas/sharp.h"
#include "canvas/assist.h"
#include "doc/enlarge.h"
#include "doc/paint.h"
#include "jobs/jobs.h"

/* What was asked for at once, and of which versions of the tiles of the picture it is. */
typedef struct {
    int refs;                   /* interface only */
    u32 canvas;
    Surface *surface;
    LONG *rev;
    float zoom, ax;
    int x0, y0, w, h;           /* in pieces, from the corner of the page */
    int cell;                   /* of the squares behind a page without paper */
    u32 squares[2];
    u32 epoch, serial;          /* serial: never repeated, so that what changed is drawn again */
    u32 **px;                   /* what the job gives; NULL where there is nothing to be drawn better */
} Batch;
typedef struct { Batch *of; int x, y; u32 tex; } Piece;

#define STEP (TILE - 2)                 /* each piece has a pixel of its neighbours around, to be blended with them when it is turned */

static VEC(Piece) all;
static bool asked;

static void leave(Batch *b)
{
    if (--b->refs) return;
    for (int i = 0; b->px && i < b->w * b->h; i++) free(b->px[i]);
    mem_free(b->px);
    mem_free(b->rev);
    surface_free(b->surface);
    mem_free(b);
}

static void drop(int i)
{
    texture_free(all.v[i].tex);
    leave(all.v[i].of);
    vec_remove(&all, i);
}

void sharp_forget(void) { while (all.n) drop(all.n - 1); }

/* ---- making them ---- */

typedef struct { Batch *b; const Enlarged *e; int tw, th; u32 **tile; } Run;

static void make(int i, void *ctx)
{
    const Run *r = ctx;
    if (r->tile[i]) enlarge_tile(r->e, i % r->tw, i / r->tw, r->tile[i]);
}

/* From the tiles to a piece, always opaque: it hides what is under it. */
static void cut(int i, void *ctx)
{
    const Run *r = ctx;
    Batch *b = r->b;
    u32 *px = b->px[i];
    int ox = i % b->w * STEP, oy = i / b->w * STEP, square = b->cell * 2;
    if (!px) return;
    for (int y = 0; y < TILE; y++) for (int x = 0; x < TILE; x++) {
        int cx = ox + x, cy = oy + y;
        u32 p = r->tile[cy / TILE * r->tw + cx / TILE][cy % TILE * TILE + cx % TILE], a = p >> 24, out = 0xFF000000u;
        if (a < 255) {
            u32 q = b->squares[((b->x0 * STEP + cx - 1 + square) / b->cell + (b->y0 * STEP + cy - 1 + square) / b->cell) & 1];
            for (int sh = 0; sh < 24; sh += 8) out |= (u32)imin(255, (int)((p >> sh & 255) + ((q >> sh & 255) * (255 - a) + 127) / 255)) << sh;
            p = out;
        }
        px[y * TILE + x] = p;
    }
}

static void make_all(Batch *b, const Enlarged *e)
{
    Run r = { b, e, (b->w * STEP + 2 + TILE - 1) / TILE, (b->h * STEP + 2 + TILE - 1) / TILE, NULL };
    r.tile = mem_alloc((size_t)(r.tw * r.th) * sizeof *r.tile);
    b->px = mem_alloc((size_t)(b->w * b->h) * sizeof *b->px);
    bool full = false;
    for (int i = 0; i < b->w * b->h; i++) {
        int x0 = i % b->w * STEP / TILE, y0 = i / b->w * STEP / TILE, x1 = (i % b->w * STEP + TILE - 1) / TILE, y1 = (i / b->w * STEP + TILE - 1) / TILE;
        bool some = false;
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) some |= enlarge_has(e, x, y);
        if (!some || !(b->px[i] = malloc(TILE * TILE * sizeof **b->px))) continue;
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
            u32 **t = &r.tile[y * r.tw + x];
            if (!*t && !(*t = malloc(TILE * TILE * sizeof **t))) full = true;
        }
    }
    if (!full) {
        jobs_for(r.tw * r.th, make, &r);
        jobs_for(b->w * b->h, cut, &r);
    } else for (int i = 0; i < b->w * b->h; i++) { free(b->px[i]); b->px[i] = NULL; }
    for (int i = 0; i < r.tw * r.th; i++) free(r.tile[i]);
    mem_free(r.tile);
}
static void arrived(void *arg)
{
    Batch *b = arg;
    asked = false;
    for (int i = all.n - 1; b->px && i >= 0; i--) {
        const Piece *p = &all.v[i];
        if (p->of->surface != b->surface || p->of->zoom != b->zoom || p->of->ax != b->ax || (p->x >= b->x0 && p->y >= b->y0 && p->x < b->x0 + b->w && p->y < b->y0 + b->h)) drop(i);
    }
    static u32 serial;
    b->serial = ++serial;
    b->epoch = texture_epoch();
    for (int i = 0; b->px && i < b->w * b->h; i++) {
        Piece p = { b, b->x0 + i % b->w, b->y0 + i / b->w, 0 };
        if (b->px[i]) {
            p.tex = texture_new();
            texture_set(p.tex, TILE, TILE, 1, b->px[i]);
            free(b->px[i]);
            b->px[i] = NULL;
        }
        b->refs++;
        vec_push(&all, p);
    }
    leave(b);
    ui_dirty_all();
}

static void job(Project *p, void *arg)
{
    Batch *b = arg;
    int i = p ? project_find(p, b->canvas) : -1;
    if (i >= 0 && p->canvas.v[i]->surface == b->surface) {
        const int box[4] = { b->x0 * STEP - 1, b->y0 * STEP - 1, (b->x0 + b->w) * STEP + 1, (b->y0 + b->h) * STEP + 1 };
        Enlarged *e = enlarge_new(p, p->canvas.v[i], (double)b->zoom * b->ax, b->zoom, box);
        make_all(b, e);
        enlarge_free(e);
    }
    project_free(p);
    jobs_to_ui(arrived, b);
}

static void ask(const Canvas *c, const int need[4])
{
    Batch *b = mem_alloc(sizeof *b);
    *b = (Batch){ .refs = 1, .canvas = c->id, .surface = surface_ref(c->surface), .zoom = view_now.zoom, .ax = view_now.ax,
                  .x0 = need[0], .y0 = need[1], .w = need[2] - need[0], .h = need[3] - need[1],
                  .cell = imax(1, (int)dp(8)), .squares = { theme.checker_a, theme.checker_b } };
    b->rev = mem_alloc((size_t)c->surface->n * sizeof *b->rev);
    for (int i = 0; i < c->surface->n; i++) b->rev[i] = c->surface->tiles[i].rev;       /* before the copy: it has this at least */
    asked = true;
    paint_freeze(job, b);
}

/* ---- on the screen ---- */

/* The tiles of the picture that are under it, first and last. */
static void under(const Canvas *c, const Piece *p, int t[4])
{
    float sx = p->of->zoom * p->of->ax, sy = p->of->zoom;
    t[0] = iclamp((int)((float)(p->x * STEP) / sx) / TILE, 0, c->tw - 1);
    t[1] = iclamp((int)((float)(p->y * STEP) / sy) / TILE, 0, c->th - 1);
    t[2] = iclamp((int)((float)((p->x + 1) * STEP) / sx) / TILE, 0, c->tw - 1);
    t[3] = iclamp((int)((float)((p->y + 1) * STEP) / sy) / TILE, 0, c->th - 1);
}

/* Is it of now? And is it at least as new as what is seen under it? */
static bool fresh(const Canvas *c, const Piece *p, LONG (*shown)(int), bool *good)
{
    int t[4];
    bool now = p->of->epoch == texture_epoch();
    *good = now;
    under(c, p, t);
    for (int y = t[1]; y <= t[3]; y++) for (int x = t[0]; x <= t[2]; x++) {
        int i = y * c->tw + x;
        LONG had = p->of->rev[i];
        if (c->surface->tiles[i].rev != had) now = false;
        if (shown(i) - had > 0) *good = false;
    }
    return now;
}

static void put(const Piece *p, Turned whole)
{
    float k = view_now.zoom / p->of->zoom, step = STEP * k, dx = (float)p->x * step, dy = (float)p->y * step;
    bool same = k == 1;
    if (view_now.angle == 0) {
        Rect r = { floorf(whole.x + dx + .5f), floorf(whole.y + dy + .5f), floorf(whole.x + dx + step + .5f), floorf(whole.y + dy + step + .5f) };
        const float in_ = 1.f / TILE;
        draw_image(r, (Rect){ in_, in_, 1 - in_, 1 - in_ }, p->tex, p->of->serial, same);
        return;
    }
    float w = fmin2(step, whole.w - dx), h = fmin2(step, whole.h - dy);
    if (w <= 0 || h <= 0) return;
    int soft = (p->x ? 0 : SOFT_LEFT) | (p->y ? 0 : SOFT_TOP) | (dx + step < whole.w ? 0 : SOFT_RIGHT) | (dy + step < whole.h ? 0 : SOFT_BOTTOM);
    draw_turned_image((Turned){ whole.x + dx * whole.c - dy * whole.s, whole.y + dx * whole.s + dy * whole.c, w, h, whole.c, whole.s },
                      w / step, h / step, p->tex, p->of->serial, same && whole.c * whole.s == 0, soft, 1);
}

void sharp_draw(const Canvas *c, Turned whole, Rect see, LONG (*shown)(int tile))
{
    const View *v = &view_now;
    if (assist.pixels || v->zoom <= 1 || rect_empty(see) || !enlarge_any(c)) { sharp_forget(); return; }
    const int x0 = imax(0, (int)floorf((see.x0 - whole.x) / STEP)), y0 = imax(0, (int)floorf((see.y0 - whole.y) / STEP));
    const int x1 = imax(x0 + 1, (int)ceilf((see.x1 - whole.x) / STEP)), y1 = imax(y0 + 1, (int)ceilf((see.y1 - whole.y) / STEP));
    int w = x1 - x0, h = y1 - y0, need[4] = { x1, y1, x0, y0 };
    u8 *have = mem_alloc((size_t)w * (size_t)h);
    bool changed = false;               /* 1: up to date; 2: there is one, of before */
    for (int i = all.n - 1; i >= 0; i--) {
        const Piece *p = &all.v[i];
        if (p->of->surface != c->surface || p->of->ax != v->ax) { drop(i); continue; }
        bool here = p->of->zoom == v->zoom, good, now;
        if (here && (p->x < x0 - 1 || p->y < y0 - 1 || p->x > x1 || p->y > y1)) { drop(i); continue; }
        now = fresh(c, p, shown, &good);
        if (here && p->x >= x0 && p->y >= y0 && p->x < x1 && p->y < y1) have[(p->y - y0) * w + p->x - x0] = now ? 1 : 2;
        if (p->tex && good) put(p, whole);
    }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        if (have[y * w + x] == 1) continue;
        changed |= have[y * w + x] == 2;
        need[0] = imin(need[0], x0 + x); need[2] = imax(need[2], x0 + x + 1);
        need[1] = imin(need[1], y0 + y); need[3] = imax(need[3], y0 + y + 1);
    }
    mem_free(have);
    if (need[0] >= need[2] || asked) return;
    if (changed && in.down[0]) { ui_wake_after(.05); return; }        /* in the middle of a stroke, nothing gets in its way */
    ask(c, need);
}
