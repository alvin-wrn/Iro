/* White balance, exposure, contrast and saturation. Light is multiplied as light; the
   other two are of how it is seen. */
#include "fx/work.h"
#include "fx/fx.h"
#include "jobs/jobs.h"

#define FINE 4096
#define STOPS 2.f                       /* what 100 of warmth is worth, between red and blue */

static double to_light(double v) { return v <= .04045 ? v / 12.92 : pow((v + .055) / 1.055, 2.4); }
static double from_light(double l) { return l <= .0031308 ? l * 12.92 : 1.055 * pow(l, 1 / 2.4) - .055; }

typedef struct { Piece *p; float gain[3], contrast, saturation; float *light, *seen; } Run;     /* seen: by the square root of the light */

static inline float table(const float *t, float v)
{
    float k = v * FINE;
    int i = (int)k;
    return t[i] + (t[i + 1] - t[i]) * (k - (float)i);
}

static void rows(int i, void *ctx)
{
    const Run *r = ctx;
    const Piece *p = r->p;
    for (int y = i * FX_ROWS; y < imin(p->h, (i + 1) * FX_ROWS); y++) {
        float *o = p->px + (size_t)y * (size_t)p->w * 4;
        for (int x = 0; x < p->w; x++, o += 4) {
            float a = o[3], v[3];
            if (a <= 0) continue;
            for (int c = 0; c < 3; c++) {
                float l = fmin2(1, table(r->light, fclamp(o[c] / a, 0, 1)) * r->gain[c]);
                v[c] = (table(r->seen, sqrtf(l)) - .5f) * r->contrast + .5f;
            }
            float grey = v[0] * .0722f + v[1] * .7152f + v[2] * .2126f;
            for (int c = 0; c < 3; c++) o[c] = fclamp(grey + (v[c] - grey) * r->saturation, 0, 1) * a;
        }
    }
}

/* BGR. What it gives to one it takes from the others, so that the light stays about the same. */
static void gains(float warmth, float tint, float ev, float g[3])
{
    float w = warmth / 100 * STOPS / 2, t = tint / 100 * STOPS / 2, stops[3] = { -w + t, -t, w + t };
    float light = .0722f * exp2f(stops[0]) + .7152f * exp2f(stops[1]) + .2126f * exp2f(stops[2]);
    for (int c = 0; c < 3; c++) g[c] = exp2f(stops[c] + ev) / light;
}

void fx_white(u32 seen, float *warmth, float *tint)
{
    double s[3];
    for (int c = 0; c < 3; c++) s[c] = log2(fmax(to_light((seen >> 8 * c & 255) / 255.), 1e-4));
    /* the three have to end up alike: b - w + t = g - t = r + w + t */
    *warmth = (float)fmin(100, fmax(-100, (s[0] - s[2]) / 2 * 200 / STOPS));
    *tint = (float)fmin(100, fmax(-100, (s[1] - (s[0] + s[2]) / 2) / 2 * 200 / STOPS));
}

void fx_color(Piece *p, const Fx *f)
{
    Run r = { .p = p, .contrast = powf(4, f->v[COLOR_CONTRAST] / 100), .saturation = 1 + f->v[COLOR_SATURATION] / 100 };
    gains(f->v[COLOR_WARMTH], f->v[COLOR_TINT], f->v[COLOR_EXPOSURE], r.gain);
    r.light = mem_alloc((FINE + 2) * 2 * sizeof *r.light);
    r.seen = r.light + FINE + 2;
    for (int i = 0; i < FINE + 2; i++) { double v = (double)i / FINE; r.light[i] = (float)to_light(v); r.seen[i] = (float)from_light(v * v); }
    jobs_for(FX_JOBS(p->h), rows, &r);
    mem_free(r.light);
}
