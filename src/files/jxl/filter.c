/* What is done to the pixels once they are all there: halved colour made whole, blocks
   that must not be seen, and pictures that were kept smaller. */
#include "files/jxl/frame.h"
#include "jobs/jobs.h"

#define ROWS 16
#define PIECES(h) (((h) + ROWS - 1) / ROWS)

bool plane_new(Plane *p, int w, int h)
{
    *p = (Plane){ .w = w, .h = h, .stride = (w + 2 * MARGIN + 7) & ~7 };
    size_t n = (size_t)p->stride * (size_t)(h + 2 * MARGIN);
    if (w < 1 || h < 1 || n > 1ull << 31 || !(p->mem = calloc(n, sizeof *p->mem))) return false;
    p->p = p->mem + MARGIN * p->stride + MARGIN;
    return true;
}

void plane_free(Plane *p) { free(p->mem); memset(p, 0, sizeof *p); }

static int mirror(int x, int n) { while (x < 0 || x >= n) x = x < 0 ? -x - 1 : 2 * n - 1 - x; return x; }

void plane_margin(Plane *p, int w, int h)
{
    for (int y = 0; y < h; y++) {
        float *r = p->p + y * p->stride;
        for (int i = 1; i <= MARGIN; i++) { r[-i] = r[mirror(-i, w)]; if (w - 1 + i < p->stride - MARGIN) r[w - 1 + i] = r[mirror(w - 1 + i, w)]; }
    }
    for (int i = 1; i <= MARGIN; i++) {
        memcpy(p->p - i * p->stride - MARGIN, p->p + mirror(-i, h) * p->stride - MARGIN, (size_t)p->stride * sizeof(float));
        if (h - 1 + i < p->h + MARGIN) memcpy(p->p + (h - 1 + i) * p->stride - MARGIN, p->p + mirror(h - 1 + i, h) * p->stride - MARGIN, (size_t)p->stride * sizeof(float));
    }
}

typedef struct { Frame *f; Plane *a, to[3]; int c, step, w, h; const float *k; const Head *im; int times; } Work;

static void swap(Plane *a, Plane *b) { Plane t = *a; *a = *b; *b = t; plane_free(b); }

/* ---- halved colour ---- */

static void wider(int i, void *ctx)
{
    const Work *w = ctx;
    for (int y = i * ROWS; y < imin(w->h, (i + 1) * ROWS); y++) {
        const float *s = w->a->p + y * w->a->stride;
        float *o = w->to[0].p + y * w->to[0].stride;
        for (int x = 0; x < w->w; x++) o[x] = .75f * s[x >> 1] + .25f * s[(x >> 1) + (x & 1 ? 1 : -1)];
    }
}

static void taller(int i, void *ctx)
{
    const Work *w = ctx;
    for (int y = i * ROWS; y < imin(w->h, (i + 1) * ROWS); y++) {
        const float *s = w->a->p + (y >> 1) * w->a->stride, *n = s + (y & 1 ? w->a->stride : -w->a->stride);
        float *o = w->to[0].p + y * w->to[0].stride;
        for (int x = 0; x < w->w; x++) o[x] = .75f * s[x] + .25f * n[x];
    }
}

bool filter_chroma(Frame *f)
{
    for (int c = 0; c < 3; c++) {
        Plane *p = &f->color[c];
        if (f->hs[c]) {
            Work w = { .a = p, .w = f->pw, .h = (f->ph + (1 << f->vs[c]) - 1) >> f->vs[c] };
            plane_margin(p, (f->pw + 1) / 2, w.h);
            if (!plane_new(&w.to[0], (f->pw + 15) & ~7, p->h)) return false;
            jobs_for(PIECES(w.h), wider, &w);
            swap(p, &w.to[0]);
        }
        if (f->vs[c]) {
            Work w = { .a = p, .w = f->pw, .h = f->ph };
            plane_margin(p, f->pw, (f->ph + 1) / 2);
            if (!plane_new(&w.to[0], p->w, (f->ph + 15) & ~7)) return false;
            jobs_for(PIECES(w.h), taller, &w);
            swap(p, &w.to[0]);
        }
    }
    return true;
}

/* ---- the edges of the blocks ---- */

static void soft(int i, void *ctx)
{
    const Work *w = ctx;
    const Frame *f = w->f;
    int st = w->a->stride;
    float k1 = f->soft_w[w->c][0], k2 = f->soft_w[w->c][1], k0 = 1 / (1 + 4 * (k1 + k2));
    k1 *= k0;
    k2 *= k0;
    for (int y = i * ROWS; y < imin(f->ph, (i + 1) * ROWS); y++) {
        const float *restrict s = w->a->p + y * st, *restrict n = s - st, *restrict m = s + st;
        float *restrict o = w->to[0].p + y * w->to[0].stride;
        for (int x = 0; x < f->pw; x++) o[x] = s[x] * k0 + (s[x - 1] + s[x + 1] + n[x] + m[x]) * k1 + (n[x - 1] + n[x + 1] + m[x - 1] + m[x + 1]) * k2;
    }
}

bool filter_soft(Frame *f)
{
    for (int c = 0; c < 3; c++) {
        Work w = { .f = f, .a = &f->color[c], .c = c };
        plane_margin(w.a, f->pw, f->ph);
        if (!plane_new(&w.to[0], w.a->w, w.a->h)) return false;
        jobs_for(PIECES(f->ph), soft, &w);
        swap(w.a, &w.to[0]);
    }
    return true;
}

/* Each pixel with those around it that look like it. */
static void edges(int i, void *ctx)
{
    static const signed char round12[12][2] = { { 0, -2 }, { -1, -1 }, { 0, -1 }, { 1, -1 }, { -2, 0 }, { -1, 0 }, { 1, 0 }, { 2, 0 }, { -1, 1 }, { 0, 1 }, { 1, 1 }, { 0, 2 } };
    static const signed char round4[4][2] = { { 0, -1 }, { -1, 0 }, { 1, 0 }, { 0, 1 } }, cross[5][2] = { { 0, 0 }, { 0, -1 }, { -1, 0 }, { 1, 0 }, { 0, 1 } };
    const Work *w = ctx;
    const Frame *f = w->f;
    const signed char (*round)[2] = w->step ? round4 : round12;
    int many = w->step ? 4 : 12, taps = w->step == 2 ? 1 : 5, st = w->a[0].stride;
    float times = 1.65f * (w->step == 0 ? f->edge_first : w->step == 1 ? 1 : f->edge_last);
    for (int y = i * ROWS; y < imin(f->ph, (i + 1) * ROWS); y++) {
        const float *p[3];
        float *o[3];
        for (int c = 0; c < 3; c++) { p[c] = w->a[c].p + y * st; o[c] = w->to[c].p + y * w->to[c].stride; }
        bool rim = (y & 7) == 0 || (y & 7) == 7;
        for (int x0 = 0; x0 < f->pw; x0 += 8) {
            int n = imin(8, f->pw - x0);
            float sigma = f->sigma[(y >> 3) * f->sw + (x0 >> 3)];
            if (sigma < -3.90524291751269967465540850526868f) { for (int c = 0; c < 3; c++) memcpy(o[c] + x0, p[c] + x0, (size_t)n * sizeof(float)); continue; }
            float inv[8], sum[8], v[3][8];
            for (int l = 0; l < 8; l++) { inv[l] = sigma * times * (rim || l == 0 || l == 7 ? f->edge_border : 1); sum[l] = 1; for (int c = 0; c < 3; c++) v[c][l] = l < n ? p[c][x0 + l] : 0; }
            for (int k = 0; k < many; k++) {
                int to = round[k][1] * st + round[k][0];
                float far_[8] = { 0 };
                for (int c = 0; c < 3; c++) for (int t = 0; t < taps; t++) {
                    const float *a = p[c] + x0 + cross[t][1] * st + cross[t][0], *b = a + to;
                    float s = f->edge_scale[c];
                    for (int l = 0; l < 8; l++) far_[l] += fabsf(a[l] - b[l]) * s;
                }
                for (int l = 0; l < 8; l++) { far_[l] = fmax2(0, 1 + far_[l] * inv[l]); sum[l] += far_[l]; }
                for (int c = 0; c < 3; c++) { const float *b = p[c] + x0 + to; for (int l = 0; l < 8; l++) v[c][l] += b[l] * far_[l]; }
            }
            for (int c = 0; c < 3; c++) for (int l = 0; l < n; l++) o[c][x0 + l] = v[c][l] / sum[l];
        }
    }
}

bool filter_edges(Frame *f)
{
    for (int step = f->edges == 3 ? 0 : 1; step < (f->edges == 1 ? 2 : 3); step++) {
        Work w = { .f = f, .a = f->color, .step = step };
        bool ok = true;
        for (int c = 0; c < 3; c++) { plane_margin(&f->color[c], f->pw, f->ph); ok &= plane_new(&w.to[c], f->color[c].w, f->color[c].h); }
        if (ok) jobs_for(PIECES(f->ph), edges, &w);
        for (int c = 0; c < 3; c++) if (ok) swap(&f->color[c], &w.to[c]); else plane_free(&w.to[c]);
        if (!ok) return false;
    }
    return true;
}

/* ---- kept smaller ---- */

static void bigger(int i, void *ctx)
{
    const Work *w = ctx;
    int n = w->times, half = n / 2, side = 5 * half, st = w->a->stride;
    float k[8][8][25];
    for (int oy = 0; oy < n; oy++) for (int ox = 0; ox < n; ox++) for (int j = 0; j < 5; j++) for (int q = 0; q < 5; q++) {
        int a = oy < half ? oy * 5 + j : (n - 1 - oy) * 5 + 4 - j, b = ox < half ? ox * 5 + q : (n - 1 - ox) * 5 + 4 - q, y = imin(a, b), x = imax(a, b);
        k[oy][ox][j * 5 + q] = w->k[side * y - y * (y - 1) / 2 + x - y];
    }
    for (int y = i * ROWS; y < imin(w->h, (i + 1) * ROWS); y++) {
        const float *s = w->a->p + y / n * st;
        float *o = w->to[0].p + y * w->to[0].stride;
        for (int x = 0; x < w->w; x++) {
            const float *c = s + x / n, *m = k[y % n][x % n];
            float v = 0, lo = *c, hi = *c;
            for (int j = 0; j < 5; j++) for (int q = 0; q < 5; q++) { float e = c[(j - 2) * st + q - 2]; v += e * m[j * 5 + q]; lo = fmin2(lo, e); hi = fmax2(hi, e); }
            o[x] = fclamp(v, lo, hi);
        }
    }
}

bool filter_bigger(const Head *im, Plane *p, int w, int h, int times)
{
    if (times == 1) return true;
    Work k = { .a = p, .w = w, .h = h, .times = times, .k = times == 2 ? im->up2 : times == 4 ? im->up4 : im->up8 };
    plane_margin(p, (w + times - 1) / times, (h + times - 1) / times);
    if (!plane_new(&k.to[0], w, h)) return false;
    jobs_for(PIECES(h), bigger, &k);
    swap(p, &k.to[0]);
    return true;
}
