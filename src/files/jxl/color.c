/* From the colours of JPEG XL to sRGB. */
#include "files/jxl/frame.h"
#include "jobs/jobs.h"

#define ROWS 16

typedef struct { const Head *im; Plane *p; float m[9]; const float *seen; } Work;

/* sRGB as it is seen, by the square root of the light: there it is almost straight. */
#define FINE 4096
static float *seen_table(void)
{
    float *t = mem_alloc((FINE + 2) * sizeof *t);
    for (int i = 0; i <= FINE + 1; i++) { double r = (double)i / FINE, l = r * r; t[i] = (float)(l <= .0031308 ? l * 12.92 : 1.055 * pow(l, 1 / 2.4) - .055); }
    return t;
}

static inline float seen(const float *t, float l)
{
    if (!(l > 0)) return 0;
    if (l >= 1) return 1;
    if (l <= .0031308f) return l * 12.92f;
    float r = sqrtf(l) * FINE;
    int i = (int)r;
    return t[i] + (t[i + 1] - t[i]) * (r - (float)i);
}

static void run(const Head *im, Plane *p, void (*row)(int, void *), const float *m)
{
    Work w = { .im = im, .p = p, .seen = seen_table() };
    if (m) memcpy(w.m, m, sizeof w.m);
    jobs_for((p->h + ROWS - 1) / ROWS, row, &w);
    mem_free((void *)w.seen);
}

static bool bright(const Head *im) { return im->curve == 16 || im->curve == 18; }

static void xyb(int i, void *ctx)
{
    const Work *w = ctx;
    const Head *im = w->im;
    float root[3], k = 255 / im->nits * (bright(im) ? im->nits / 203 : 1);
    for (int c = 0; c < 3; c++) root[c] = cbrtf(im->bias[c]);
    for (int y = i * ROWS; y < imin(w->p[0].h, (i + 1) * ROWS); y++) {
        float *p[3];
        for (int c = 0; c < 3; c++) p[c] = w->p[c].p + y * w->p[c].stride;
        for (int x = 0; x < w->p[0].w; x++) {
            float a = p[1][x] + p[0][x] - root[0], b = p[1][x] - p[0][x] - root[1], c = p[2][x] - root[2];
            a = a * a * a + im->bias[0]; b = b * b * b + im->bias[1]; c = c * c * c + im->bias[2];
            for (int o = 0; o < 3; o++) p[o][x] = seen(w->seen, (im->opsin[o * 3] * a + im->opsin[o * 3 + 1] * b + im->opsin[o * 3 + 2] * c) * k);
        }
    }
}

void color_from_xyb(const Head *im, Plane *p) { run(im, p, xyb, NULL); }

static void ycc(int i, void *ctx)
{
    const Work *w = ctx;
    for (int y = i * ROWS; y < imin(w->p[0].h, (i + 1) * ROWS); y++) {
        float *p[3];
        for (int c = 0; c < 3; c++) p[c] = w->p[c].p + y * w->p[c].stride;
        for (int x = 0; x < w->p[0].w; x++) {
            float b = p[0][x], l = p[1][x] + 128.f / 255, r = p[2][x];
            p[0][x] = l + 1.402f * r;
            p[1][x] = l - .114f * 1.772f / .587f * b - .299f * 1.402f / .587f * r;
            p[2][x] = l + 1.772f * b;
        }
    }
}

void color_from_ycc(Plane *p)
{
    Work w = { .p = p };
    jobs_for((p->h + ROWS - 1) / ROWS, ycc, &w);
}

/* ---- the space a picture says it is in ---- */

static float light(const Head *im, float v)
{
    float a = fabsf(v), r;
    switch (im->curve) {
    case 0: r = powf(a, (float)(1 / im->gamma)); break;
    case 1: r = a < .081f ? a / 4.5f : powf((a + .099f) / 1.099f, 1 / .45f); break;
    case 8: r = a; break;
    case 16: { float q = powf(a, 1 / 78.84375f); r = powf(fmax2(q - .8359375f, 0) / (18.8515625f - 18.6875f * q), 1 / .1593017578125f) * 10000 / 203; break; }
    case 17: r = powf(a, 2.6f); break;
    case 18: r = (a <= .5f ? a * a / 3 : (expf((a - .55991073f) / .17883277f) + .28466892f) / 12) * 1000 / 203; break;
    default: r = a <= .04045f ? a / 12.92f : powf((a + .055f) / 1.055f, 2.4f);
    }
    return v < 0 ? -r : r;
}

static void space(int i, void *ctx)
{
    const Work *w = ctx;
    for (int y = i * ROWS; y < imin(w->p[0].h, (i + 1) * ROWS); y++) {
        float *p[3];
        for (int c = 0; c < 3; c++) p[c] = w->p[c].p + y * w->p[c].stride;
        for (int x = 0; x < w->p[0].w; x++) {
            float v[3];
            for (int c = 0; c < 3; c++) v[c] = light(w->im, p[c][x]);
            for (int o = 0; o < 3; o++) p[o][x] = seen(w->seen, w->m[o * 3] * v[0] + w->m[o * 3 + 1] * v[1] + w->m[o * 3 + 2] * v[2]);
        }
    }
}

static void invert(const double *m, double *o)
{
    double d = 0;
    for (int i = 0; i < 3; i++) d += m[i] * (m[3 + (i + 1) % 3] * m[6 + (i + 2) % 3] - m[3 + (i + 2) % 3] * m[6 + (i + 1) % 3]);
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) {
        int a = (c + 1) % 3, b = (c + 2) % 3, e = (r + 1) % 3, f = (r + 2) % 3;
        o[r * 3 + c] = (m[a * 3 + e] * m[b * 3 + f] - m[a * 3 + f] * m[b * 3 + e]) / d;
    }
}

static void times(const double *a, const double *b, double *o)
{
    double t[9];
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) t[r * 3 + c] = a[r * 3] * b[c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
    memcpy(o, t, sizeof t);
}

/* To XYZ, with white where that of sRGB is. */
static void to_xyz(const double *xy, const double *white, double *o)
{
    static const double cone[9] = { .8951, .2664, -.1614, -.7502, 1.7135, .0367, .0389, -.0685, 1.0296 }, d65[3] = { .3127 / .3290, 1, (1 - .3127 - .3290) / .3290 };
    double m[9], back[9], w[3] = { white[0] / white[1], 1, (1 - white[0] - white[1]) / white[1] }, move[9] = { 0 };
    for (int c = 0; c < 3; c++) { m[c] = xy[c * 2] / xy[c * 2 + 1]; m[3 + c] = 1; m[6 + c] = (1 - xy[c * 2] - xy[c * 2 + 1]) / xy[c * 2 + 1]; }
    invert(m, back);
    for (int c = 0; c < 3; c++) { double s = back[c * 3] * w[0] + back[c * 3 + 1] * w[1] + back[c * 3 + 2] * w[2]; for (int r = 0; r < 3; r++) m[r * 3 + c] *= s; }
    for (int r = 0; r < 3; r++) {
        double a = 0, b = 0;
        for (int c = 0; c < 3; c++) { a += cone[r * 3 + c] * w[c]; b += cone[r * 3 + c] * d65[c]; }
        for (int c = 0; c < 3; c++) move[r * 3 + c] = cone[r * 3 + c] * b / a;
    }
    invert(cone, back);
    times(back, move, move);
    times(move, m, o);
}

void color_to_srgb(const Head *im, Plane *p)
{
    static const double srgb[6] = { .64, .33, .30, .60, .15, .06 }, wide[6] = { .708, .292, .170, .797, .131, .046 }, p3[6] = { .680, .320, .265, .690, .150, .060 };
    static const double d65[2] = { .3127, .3290 }, e[2] = { 1 / 3., 1 / 3. }, dci[2] = { .314, .351 };
    if (im->curve == 13 && (im->grey || (im->primaries == 1 && im->white == 1))) return;
    double a[9], b[9];
    float m[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    if (!im->grey) {
        const double *xy = im->primaries == 2 ? im->pxy : im->primaries == 9 ? wide : im->primaries == 11 ? p3 : srgb, *w = im->white == 2 ? im->wxy : im->white == 10 ? e : im->white == 11 ? dci : d65;
        for (int i = 0; i < 6; i++) if (!(fabs(xy[i | 1]) > 1e-4)) return;
        if (!(fabs(w[1]) > 1e-4)) return;
        to_xyz(xy, w, a);
        double back[9];
        to_xyz(srgb, d65, b);
        invert(b, back);
        times(back, a, a);
        for (int i = 0; i < 9; i++) m[i] = (float)a[i];
    }
    run(im, p, space, m);
}
