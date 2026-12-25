/* What goes around the shape of a layer, or over its edge from inside: shadow, glow
   and outline. All start from how covered each place is. */
#include "fx/work.h"
#include "jobs/jobs.h"

typedef struct {
    Piece *p;
    const Fx *f;
    bool not_;                          /* what is not covered, instead */
    int dx, dy;
    float color[2][3], ax, ay, base;    /* place along the angle: x * ax + y * ay + base, from 0 to 1 */
} Run;

static Run run_for(Piece *p, const Fx *f)
{
    Run r = { .p = p, .f = f };
    for (int k = 0; k < 2; k++) for (int c = 0; c < 3; c++) r.color[k][c] = (float)(f->color[k] >> 8 * c & 255) / 255;
    return r;
}

static void cover(int i, void *ctx)
{
    const Run *r = ctx;
    const Piece *p = r->p;
    for (int y = i * FX_ROWS; y < imin(p->h, (i + 1) * FX_ROWS); y++) {
        float *o = p->mask + (size_t)y * (size_t)p->w;
        int from = y - r->dy;
        for (int x = 0; x < p->w; x++) {
            int fx = x - r->dx;
            float a = from < 0 || from >= p->h || fx < 0 || fx >= p->w ? 0 : p->px[((size_t)from * (size_t)p->w + (size_t)fx) * 4 + 3];
            o[x] = r->not_ ? 1 - a : a;
        }
    }
}

/* Colour times a, under what there is or over it without going out of it. */
static inline void put(float *p, const float *color, float a, bool inside)
{
    if (inside) { for (int c = 0; c < 3; c++) p[c] += (color[c] * p[3] - p[c]) * a; return; }
    float k = (1 - p[3]) * a;
    for (int c = 0; c < 3; c++) p[c] += color[c] * k;
    p[3] += k;
}

static void shape(Piece *p, const Run *r, float grow, float sigma)
{
    jobs_for(FX_JOBS(p->h), cover, (void *)r);
    if (grow > 0) {
        fx_grow(p->mask, p->more, p->w, p->h, grow);
        float *t = p->mask;
        p->mask = p->more;
        p->more = t;
    }
    if (sigma > 0) fx_blur(p->mask, p->w, p->h, 1, sigma);
}

static void plain(int i, void *ctx)
{
    const Run *r = ctx;
    const Piece *p = r->p;
    float k = r->f->v[r->f->kind == FX_SHADOW ? (int)SHADOW_OPACITY : (int)OUTLINE_OPACITY] / 100;
    for (int y = i * FX_ROWS; y < imin(p->h, (i + 1) * FX_ROWS); y++) {
        const float *m = p->mask + (size_t)y * (size_t)p->w;
        float *o = p->px + (size_t)y * (size_t)p->w * 4;
        for (int x = 0; x < p->w; x++) if (m[x] > 0) put(o + x * 4, r->color[0], m[x] * k, r->not_);
    }
}

void fx_shadow(Piece *p, const Fx *f)
{
    Run r = run_for(p, f);
    double a = f->v[SHADOW_ANGLE] * IRO_PI / 180;
    r.dx = (int)lround(cos(a) * f->v[SHADOW_DISTANCE]);
    r.dy = (int)lround(-sin(a) * f->v[SHADOW_DISTANCE]);
    shape(p, &r, f->v[SHADOW_GROW], f->v[SHADOW_BLUR] / 2);
    jobs_for(FX_JOBS(p->h), plain, &r);
}

void fx_outline(Piece *p, const Fx *f)
{
    if (f->v[OUTLINE_WIDTH] <= 0) return;
    Run r = run_for(p, f);
    r.not_ = f->v[OUTLINE_INSIDE] != 0;
    shape(p, &r, f->v[OUTLINE_WIDTH], 0);
    jobs_for(FX_JOBS(p->h), plain, &r);
}

static void light(int i, void *ctx)
{
    const Run *r = ctx;
    const Piece *p = r->p;
    float k = r->f->v[GLOW_OPACITY] / 100, fade = r->f->v[GLOW_FADE] / 100;
    bool along = r->f->v[GLOW_ALONG] != 0;
    for (int y = i * FX_ROWS; y < imin(p->h, (i + 1) * FX_ROWS); y++) {
        const float *m = p->mask + (size_t)y * (size_t)p->w;
        float *o = p->px + (size_t)y * (size_t)p->w * 4, color[3];
        for (int x = 0; x < p->w; x++) {
            if (m[x] <= 0) continue;
            float near_ = fmin2(1, m[x] * 2);               /* at the edge half of the blur is gone */
            float t = fclamp((float)x * r->ax + (float)y * r->ay + r->base, 0, 1), c = along ? t : 1 - near_;
            for (int q = 0; q < 3; q++) color[q] = r->color[0][q] + (r->color[1][q] - r->color[0][q]) * c;
            put(o + x * 4, color, near_ * k * (1 - fade * (1 - t)), r->not_);
        }
    }
}

void fx_glow(Piece *p, const Fx *f)
{
    Run r = run_for(p, f);
    r.not_ = f->v[GLOW_INSIDE] != 0;
    /* from one end of the layer to the other, in that direction, with what it spreads */
    double a = f->v[GLOW_ANGLE] * IRO_PI / 180, ux = cos(a), uy = -sin(a), spread = r.not_ ? 0 : f->v[GLOW_GROW] + f->v[GLOW_SIZE] / 2;
    double w = p->shape[2] - p->shape[0], h = p->shape[3] - p->shape[1], half = fmax(.5, (fabs(ux) * w + fabs(uy) * h) / 2 + spread);
    double mx = (p->shape[0] + p->shape[2]) / 2. - p->x - .5, my = (p->shape[1] + p->shape[3]) / 2. - p->y - .5;
    r.ax = (float)(ux / (2 * half));
    r.ay = (float)(uy / (2 * half));
    r.base = (float)(.5 - (mx * ux + my * uy) / (2 * half));
    shape(p, &r, f->v[GLOW_GROW], f->v[GLOW_SIZE] / 2);
    jobs_for(FX_JOBS(p->h), light, &r);
}
