/* A Gaussian blur made of three means, whose width need not be whole. What it takes
   does not depend on how wide it is. */
#include "fx/work.h"
#include "jobs/jobs.h"

#define STRIP 64

typedef struct { int r; float edge, scale; } Mean;      /* r whole ones at each side, and a bit of one more */

static Mean mean_for(float sigma)
{
    double v = (double)sigma * sigma / 3, side = sqrt(12 * v + 1);
    int r = imax(0, (int)floor((side - 1) / 2));
    double n = 2 * r + 1, own = r * (r + 1.) * (2 * r + 1) / 3, edge = fmax(0, (v * n - own) / (2 * ((r + 1.) * (r + 1) - v)));
    return (Mean){ r, (float)edge, (float)(1 / (n + 2 * edge)) };
}

int fx_blur_reach(float sigma) { return sigma > .05f ? 3 * (mean_for(sigma).r + 1) : 0; }

/* Along n places of `lanes` numbers each. */
static void pass(const float *restrict in_, float *restrict out, int n, int lanes, Mean m)
{
    static const float none[STRIP];
    float sum[STRIP] = { 0 };
    for (int i = 0; i <= m.r && i < n; i++) for (int l = 0; l < lanes; l++) sum[l] += in_[i * lanes + l];
    for (int i = 0; i < n; i++) {
        const float *lo = i - m.r - 1 >= 0 ? in_ + (i - m.r - 1) * lanes : none, *hi = i + m.r + 1 < n ? in_ + (i + m.r + 1) * lanes : none;
        const float *last = i - m.r >= 0 ? in_ + (i - m.r) * lanes : none;
        float *o = out + i * lanes;
        for (int l = 0; l < lanes; l++) { o[l] = (sum[l] + m.edge * (lo[l] + hi[l])) * m.scale; sum[l] += hi[l] - last[l]; }
    }
}

typedef struct { float *p; int w, h, lanes; Mean m; } Run;

static void rows(int i, void *ctx)
{
    const Run *r = ctx;
    size_t n = (size_t)r->w * (size_t)r->lanes;
    float *t = mem_alloc(n * 2 * sizeof *t);
    for (int y = i * FX_ROWS; y < imin(r->h, (i + 1) * FX_ROWS); y++) {
        float *p = r->p + (size_t)y * n;
        pass(p, t, r->w, r->lanes, r->m);
        pass(t, t + n, r->w, r->lanes, r->m);
        pass(t + n, p, r->w, r->lanes, r->m);
    }
    mem_free(t);
}

static void columns(int i, void *ctx)
{
    const Run *r = ctx;
    size_t wide = (size_t)r->w * (size_t)r->lanes, from = (size_t)i * STRIP, k = wide - from < STRIP ? wide - from : STRIP, n = k * (size_t)r->h;
    float *t = mem_alloc(n * 2 * sizeof *t), *u = t + n;
    for (int y = 0; y < r->h; y++) memcpy(t + (size_t)y * k, r->p + (size_t)y * wide + from, k * sizeof *t);
    pass(t, u, r->h, (int)k, r->m);
    pass(u, t, r->h, (int)k, r->m);
    pass(t, u, r->h, (int)k, r->m);
    for (int y = 0; y < r->h; y++) memcpy(r->p + (size_t)y * wide + from, u + (size_t)y * k, k * sizeof *t);
    mem_free(t);
}

void fx_blur(float *p, int w, int h, int lanes, float sigma)
{
    if (sigma <= .05f) return;
    Run r = { p, w, h, lanes, mean_for(sigma) };
    jobs_for(FX_JOBS(h), rows, &r);
    jobs_for((w * lanes + STRIP - 1) / STRIP, columns, &r);
}
