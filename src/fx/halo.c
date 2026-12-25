/* The halo of a layer. For each pixel: how far the edge of the layer is, towards where it
   is seen from the middle of the layer or of its piece, and with both a place in the plane. */
#include "fx/halo_map.h"
#include "fx/work.h"
#include "jobs/jobs.h"

#define COVERED .125f                   /* the edge is where there is this much: the end of something soft is nowhere */
#define LIT 1024                        /* places in the table of how far a straight edge would be */
#define SOFT .08f                       /* of its length: where two edges are as far, what is of each one joins */

typedef struct {
    Piece *p;
    const Fx *f;
    HaloMap *map;
    float *mask, *far_, *soft, *way, *apart, *lit, *edge;
    int *near_;
    float most, mean, sigma, cap, tips, hollows;
    int dx, dy;
    bool inside;
} Run;

static float most_of(const Fx *f) { return fmax2(fmax2(f->v[HALO_RIGHT], f->v[HALO_LEFT]), fmax2(f->v[HALO_UP], f->v[HALO_DOWN])); }
static float soft_of(const Fx *f) { float s = most_of(f) * SOFT; return s < .5f ? 0 : s; }

/* Of the light: at the end of the halo there is still some of a straight edge in it. */
static float light_of(const Fx *f)
{
    float s = most_of(f) * f->v[HALO_LIGHT] / 200;
    return (f->v[HALO_TIPS] > 0 || f->v[HALO_HOLLOWS] > 0) && s >= .5f ? s : 0;
}

bool fx_halo_even(const Fx *f)
{
    return (!f->points || (Even)f->v[HALO_SYMMETRY] == EVEN_ALL) && f->v[HALO_RIGHT] == f->v[HALO_LEFT] && f->v[HALO_RIGHT] == f->v[HALO_UP] && f->v[HALO_RIGHT] == f->v[HALO_DOWN];
}

int fx_halo_reach(const Fx *f)
{
    int own = (int)ceilf(most_of(f)) + 2 * fx_blur_reach(soft_of(f));
    return (int)ceilf(fmax2(fabsf(f->v[HALO_X]), fabsf(f->v[HALO_Y]))) + imax(own, fx_blur_reach(light_of(f))) + 4;
}

static void covered(int i, void *ctx)
{
    const Run *r = ctx;
    size_t w = (size_t)r->p->w, to = (size_t)imin(r->p->h, (i + 1) * FX_ROWS) * w;
    for (size_t k = (size_t)i * FX_ROWS * w; k < to; k++) { float a = r->p->px[k * 4 + 3]; r->mask[k] = r->inside ? 1 - a : a; }
}

/* What stops the light: all that the edge is around, though it can be seen through. Of the
   inside it is the same seen the other way around, since outside of the piece there is nothing. */
static void alpha(int i, void *ctx)
{
    const Run *r = ctx;
    size_t w = (size_t)r->p->w, to = (size_t)imin(r->p->h, (i + 1) * FX_ROWS) * w;
    for (size_t k = (size_t)i * FX_ROWS * w; k < to; k++) { float a = r->p->px[k * 4 + 3]; r->lit[k] = r->inside ? fmax2(0, 1 - (1 - a) / COVERED) : fmin2(1, a / COVERED); }
}

static void labelled(int i, void *ctx)
{
    const Run *r = ctx;
    const Islands *s = r->p->islands;
    for (int y = i * FX_ROWS; y < imin(r->p->h, (i + 1) * FX_ROWS); y++) {
        float *o = r->soft + (size_t)y * (size_t)r->p->w;
        int sy = y + r->p->y - s->y;
        for (int x = 0; x < r->p->w; x++) {
            int sx = x + r->p->x - s->x;
            o[x] = sx >= 0 && sy >= 0 && sx < s->w && sy < s->h && s->label[(size_t)sy * (size_t)s->w + (size_t)sx] ? 1.f : 0.f;
        }
    }
}

/* To be blurred, it is how near it is: so what is out of the piece is far away. */
static void capped(int i, void *ctx)
{
    const Run *r = ctx;
    size_t w = (size_t)r->p->w, to = (size_t)imin(r->p->h, (i + 1) * FX_ROWS) * w;
    for (size_t k = (size_t)i * FX_ROWS * w; k < to; k++) { r->far_[k] = fmin2(r->far_[k], r->cap); r->soft[k] = r->cap - r->far_[k]; }
}

static inline float ease(float t) { t = fclamp(t, 0, 1); return t * t * (3 - 2 * t); }

/* Next to the edge it stays exact. */
static void softened(int i, void *ctx)
{
    const Run *r = ctx;
    size_t w = (size_t)r->p->w, to = (size_t)imin(r->p->h, (i + 1) * FX_ROWS) * w;
    for (size_t k = (size_t)i * FX_ROWS * w; k < to; k++) r->far_[k] += (r->cap - r->soft[k] - r->far_[k]) * ease(r->far_[k] / (2.5f * r->sigma));
}

/* A light that is not a point goes around the shape: behind a tip more of it arrives than behind
   a straight edge, and in a hollow less. How much of it each place has in front is the shape,
   blurred; and what is asked is how far a straight edge would be to cover as much. So next to
   one nothing changes, whatever the size of the light. */
static bool edge_table(Run *r, float sigma)
{
    int n = fx_blur_reach(sigma) + 2, k = 0;
    float *step = calloc((size_t)n * 2, sizeof *step);
    if (!step) return false;
    for (int i = 0; i < n; i++) step[i] = 1;
    fx_blur(step, n * 2, 1, 1, sigma);
    float whole = step[n] + step[n - 1];             /* what is left of all of it in a single row: both sides of the edge */
    for (int i = LIT; i >= 0; i--) {    /* by the square root of twice what is covered, from the half to nothing */
        float want = (float)i / LIT;
        want = want * want / 2 * whole;
        while (k + 1 < n && step[n + k + 1] > want) k++;
        float a = step[n + k], b = k + 1 < n ? step[n + k + 1] : 0;
        r->edge[i] = want >= a ? 0 : (float)k + fmin2(1, a > b ? (a - want) / (a - b) : 1);
    }
    r->edge[LIT + 1] = r->edge[LIT];
    free(step);
    return true;
}

static void bent(int i, void *ctx)
{
    const Run *r = ctx;
    size_t w = (size_t)r->p->w, to = (size_t)imin(r->p->h, (i + 1) * FX_ROWS) * w;
    for (size_t k = (size_t)i * FX_ROWS * w; k < to; k++) {
        float c = r->inside ? 1 - r->lit[k] : r->lit[k], d = fmax2(0, r->far_[k]);
        float u = sqrtf(fclamp(c * 2, 0, 1)) * LIT;
        int q = (int)u;
        float more = r->edge[q] + (r->edge[q + 1] - r->edge[q]) * (u - (float)q) - d;
        float how = more > 0 ? r->tips : r->hollows;
        if (more != 0 && how > 0) r->far_[k] = d + more * how;
    }
}

/* Its length says how sure it is: in the very middle every direction is as good. */
static void directions(int i, void *ctx)
{
    const Run *r = ctx;
    const Piece *p = r->p;
    const float whole[4] = { (float)(p->shape[0] + p->shape[2]) / 2, (float)(p->shape[1] + p->shape[3]) / 2, (float)(p->shape[2] - p->shape[0]) / 2, (float)(p->shape[3] - p->shape[1]) / 2 };
    for (int y = i * FX_ROWS; y < imin(p->h, (i + 1) * FX_ROWS); y++) for (int x = 0; x < p->w; x++) {
        size_t k = (size_t)y * (size_t)p->w + (size_t)x;
        const float *b = whole;
        if (r->near_ && r->near_[k] >= 0) {
            const Islands *s = p->islands;
            int sx = r->near_[k] % p->w + p->x - s->x, sy = r->near_[k] / p->w + p->y - s->y;
            b = s->box[s->label[(size_t)sy * (size_t)s->w + (size_t)sx] - 1];
        }
        float d = fmax2(0, r->far_[k]) * (r->inside ? -1.f : 1.f);
        float qx = ((float)(p->x + x) + .5f - b[0]) / fmax2(.5f, b[2] + d), qy = (b[1] - (float)(p->y + y) - .5f) / fmax2(.5f, b[3] + d), l = hypotf(qx, qy);
        float sure = l > 0 ? ease(fmax2(fabsf(qx), fabsf(qy)) * 1.25f) / l : 0;
        r->way[k * 2] = qx * sure;
        r->way[k * 2 + 1] = qy * sure;
    }
}

/* Over the colours of the layer, without going out of them. */
static void over(float *o, const float h[4], Blend how)
{
    float under[3], own[3], got[3];
    if (o[3] <= 0) return;
    for (int c = 0; c < 3; c++) { under[c] = fmin2(1, o[c] / o[3]); own[c] = fmin2(1, h[c] / h[3]); }
    blend_one(how, under, own, got);
    for (int c = 0; c < 3; c++) o[c] = (under[c] + (got[c] - under[c]) * h[3]) * o[3];
}

static void painted(int i, void *ctx)
{
    const Run *r = ctx;
    const Piece *p = r->p;
    Blend how = (Blend)r->f->v[HALO_BLEND];
    for (int y = i * FX_ROWS; y < imin(p->h, (i + 1) * FX_ROWS); y++) {
        int sy = y - r->dy;
        if (sy < 0 || sy >= p->h) continue;
        for (int x = imax(0, r->dx); x < imin(p->w, p->w + r->dx); x++) {
            size_t k = (size_t)sy * (size_t)p->w + (size_t)(x - r->dx), to = (size_t)y * (size_t)p->w + (size_t)x;
            float d = r->far_[k], vx = 0, vy = 0, sure = 0, length = r->most, h[4];
            if (d >= r->most) continue;
            if (r->way) {
                vx = r->way[k * 2]; vy = r->way[k * 2 + 1];
                sure = hypotf(vx, vy);
                if (sure > 0) length = r->mean + (halo_reach(r->f->v, vx / sure, vy / sure) - r->mean) * fmin2(1, sure);
            }
            float cover = fmax2(fclamp(length - d, 0, 1), d <= 0 ? r->mask[k] : 0);
            if (cover <= 0) continue;
            halo_look(r->map, vx, vy, d <= 0 ? 0 : length > 0 ? d / length : 1, fmin2(1, sure), h);
            for (int c = 0; c < 4; c++) h[c] *= cover;
            if (h[3] <= 0) continue;
            float *o = p->px + to * 4;
            if (r->inside) over(o, h, how);
            else if (r->apart) memcpy(r->apart + to * 4, h, sizeof h);
            else { float u = 1 - o[3]; for (int c = 0; c < 4; c++) o[c] += h[c] * u; }
        }
    }
}

bool fx_halo(Piece *p, const Fx *f, float *apart)
{
    size_t n = (size_t)p->w * (size_t)p->h;
    bool even = fx_halo_even(f), pieces = !even && f->v[HALO_ISLANDS] != 0 && p->islands && p->islands->n > 1, ok;
    Run r = { .p = p, .f = f, .apart = apart, .most = most_of(f), .sigma = soft_of(f), .inside = f->v[HALO_INSIDE] != 0 };
    if (!f->points) return true;
    r.mean = (f->v[HALO_RIGHT] + f->v[HALO_UP] + f->v[HALO_LEFT] + f->v[HALO_DOWN]) / 4;
    r.cap = r.most + (float)fx_blur_reach(r.sigma) + 1;
    r.dx = (int)lroundf(f->v[HALO_X]);
    r.dy = (int)lroundf(-f->v[HALO_Y]);
    r.map = malloc(sizeof *r.map);
    r.mask = malloc(n * sizeof *r.mask);
    r.far_ = malloc(n * sizeof *r.far_);
    r.soft = malloc(n * sizeof *r.soft);
    float light = light_of(f);
    r.tips = f->v[HALO_TIPS] / 100;
    r.hollows = f->v[HALO_HOLLOWS] / 100;
    r.lit = light > 0 ? malloc(n * sizeof *r.lit) : NULL;
    r.edge = light > 0 ? malloc((LIT + 2) * sizeof *r.edge) : NULL;
    r.way = even ? NULL : malloc(n * 2 * sizeof *r.way);
    r.near_ = pieces ? malloc(n * sizeof *r.near_) : NULL;
    ok = r.map && r.mask && r.far_ && r.soft && (even || r.way) && (!pieces || r.near_) && (light <= 0 || (r.lit && r.edge && edge_table(&r, light)));
    if (ok) {
        halo_map(r.map, f);
        jobs_for(FX_JOBS(p->h), covered, &r);
        if (pieces) {
            jobs_for(FX_JOBS(p->h), labelled, &r);
            ok = fx_far(r.soft, .5f, r.far_, r.near_, p->w, p->h);
        }
        ok = ok && fx_far(r.mask, COVERED, r.far_, NULL, p->w, p->h);
    }
    if (ok) {
        jobs_for(FX_JOBS(p->h), capped, &r);
        if (r.sigma > 0) {
            fx_blur(r.soft, p->w, p->h, 1, r.sigma);
            jobs_for(FX_JOBS(p->h), softened, &r);
        }
        if (!even) {
            jobs_for(FX_JOBS(p->h), directions, &r);
            if (pieces && r.sigma > 0) fx_blur(r.way, p->w, p->h, 2, r.sigma);
        }
        if (light > 0) {
            jobs_for(FX_JOBS(p->h), alpha, &r);
            fx_blur(r.lit, p->w, p->h, 1, light);
            jobs_for(FX_JOBS(p->h), bent, &r);
        }
        jobs_for(FX_JOBS(p->h), painted, &r);
    }
    free(r.map);
    free(r.mask);
    free(r.far_);
    free(r.soft);
    free(r.way);
    free(r.near_);
    free(r.lit);
    free(r.edge);
    return ok;
}
