#include "doc/white.h"
#include "fx/fx.h"
#include "jobs/jobs.h"

static double light[256];

static void prepare(void) { for (int i = 0; i < 256; i++) { double v = i / 255.; light[i] = v <= .04045 ? v / 12.92 : pow((v + .055) / 1.055, 2.4); } }

static u32 seen(const double s[3], double n)
{
    u32 v = 0xFF000000u;
    double most = fmax(s[0], fmax(s[1], s[2])) / n, k = most > 0 ? .8 / most / n : 0;       /* bright, so that nothing is lost in rounding */
    for (int c = 0; c < 3; c++) { double l = s[c] * k; v |= (u32)(255 * (l <= .0031308 ? l * 12.92 : 1.055 * pow(l, 1 / 2.4) - .055) + .5) << 8 * c; }
    return v;
}

static bool pixel(u32 p, double out[3])
{
    u32 a = p >> 24;
    if (a < 8) return false;
    for (int c = 0; c < 3; c++) out[c] = light[imin(255, (int)(((p >> 8 * c & 255) * 255 + a / 2) / a))];
    return true;
}

/* The brightest that is not burnt says the colour of the light; what stands out in
   colour says less. */
typedef struct { const Store *s; double (*sum)[4]; double most; } Guess;

static void brightest(int i, void *ctx)
{
    Guess *g = ctx;
    const Block *b = g->s->at[i];
    double v[3];
    for (int k = 0; b && k < TILE * TILE; k += 7) {
        if (!pixel(b->px[k], v) || fmax(v[0], fmax(v[1], v[2])) > .97) continue;
        g->sum[i][3] = fmax(g->sum[i][3], fmin(v[0], fmin(v[1], v[2])));
    }
}

static void gather(int i, void *ctx)
{
    Guess *g = ctx;
    const Block *b = g->s->at[i];
    double v[3], n = 0, s[3] = { 0 };
    for (int k = 0; b && k < TILE * TILE; k += 7) {
        if (!pixel(b->px[k], v) || fmax(v[0], fmax(v[1], v[2])) > .97) continue;
        double least = fmin(v[0], fmin(v[1], v[2]));
        if (least < g->most * .5) continue;
        for (int c = 0; c < 3; c++) s[c] += v[c];
        n++;
    }
    memcpy(g->sum[i], s, sizeof s);
    g->sum[i][3] = n;
}

static bool guess(const Store *s, u32 *out)
{
    int n = s->w * s->h;
    Guess g = { s, mem_alloc((size_t)n * sizeof *g.sum), 0 };
    double all[4] = { 0 };
    jobs_for(n, brightest, &g);
    for (int i = 0; i < n; i++) g.most = fmax(g.most, g.sum[i][3]);
    jobs_for(n, gather, &g);
    for (int i = 0; i < n; i++) for (int c = 0; c < 4; c++) all[c] += g.sum[i][c];
    mem_free(g.sum);
    if (all[3] < 1) return false;
    *out = seen(all, all[3]);
    return true;
}

static bool look(const Canvas *c, const Store *s, int x, int y, int around, u32 *out)
{
    double sum[3] = { 0 }, v[3], n = 0;
    for (int j = imax(0, y - around); j <= imin(c->h - 1, y + around); j++)
        for (int i = imax(0, x - around); i <= imin(c->w - 1, x + around); i++) {
            const Block *b = store_get(s, i / TILE, j / TILE);
            if (!b || !pixel(b->px[(j % TILE) * TILE + i % TILE], v)) continue;
            for (int k = 0; k < 3; k++) sum[k] += v[k];
            n++;
        }
    if (n < 1 || sum[0] + sum[1] + sum[2] <= 0) return false;
    *out = seen(sum, n);
    return true;
}

Effects *white_effects(const Canvas *c, const Layer *l, int x, int y, int around)
{
    Effects *e = effects_new(l->fx);
    u32 v;
    prepare();
    if (around > 0 ? !look(c, l->store, x, y, around, &v) : !guess(l->store, &v)) return e;
    int i = 0;
    while (i < e->n && e->v[i].kind != FX_COLOR) i++;
    if (i == e->n) {
        if (e->n == FX_MOST) return e;
        memmove(e->v + 1, e->v, (size_t)e->n++ * sizeof *e->v);         /* the light, before what is put around */
        e->v[i = 0] = fx_usual(FX_COLOR);
    }
    e->v[i].off = false;
    fx_white(v, &e->v[i].v[COLOR_WARMTH], &e->v[i].v[COLOR_TINT]);
    return e;
}
