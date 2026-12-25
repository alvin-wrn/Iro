/* How far each pixel is from what is covered, exactly. The pixels of the edge, half
   covered, say where in them the edge is. */
#include "fx/work.h"
#include "jobs/jobs.h"

#define NEVER 1000000

typedef struct { const float *in_; float level, *out; int *up, *at; int w, h; } Run;       /* up: rows to the closest one in its column, with sign */

static void columns(int i, void *ctx)
{
    const Run *r = ctx;
    int x0 = i * 64, x1 = imin(r->w, x0 + 64);
    for (int y = 0; y < r->h; y++) for (int x = x0; x < x1; x++) {
        size_t k = (size_t)y * (size_t)r->w + (size_t)x;
        r->up[k] = r->in_[k] >= r->level ? 0 : y ? imax(r->up[k - (size_t)r->w] - 1, -NEVER) : -NEVER;
    }
    for (int y = r->h - 2; y >= 0; y--) for (int x = x0; x < x1; x++) {
        size_t k = (size_t)y * (size_t)r->w + (size_t)x;
        int down = r->up[k + (size_t)r->w] <= -NEVER ? NEVER : r->up[k + (size_t)r->w] + 1;
        if (r->up[k + (size_t)r->w] >= 0 && down < -r->up[k]) r->up[k] = down;
    }
}

static void rows(int i, void *ctx)
{
    const Run *r = ctx;
    int *at = mem_alloc((size_t)r->w * sizeof *at);
    double *from = mem_alloc((size_t)(r->w + 1) * sizeof *from);
    for (int y = i * FX_ROWS; y < imin(r->h, (i + 1) * FX_ROWS); y++) {
        size_t row = (size_t)y * (size_t)r->w;
        const int *up = r->up + row;
        int n = 0;
        /* of the parabolas of all columns, those that are the lowest somewhere */
        for (int x = 0; x < r->w; x++) {
            if (abs(up[x]) >= NEVER) continue;
            double f = (double)up[x] * up[x] + (double)x * x, s = -1e18;
            while (n) {
                double g = (double)up[at[n - 1]] * up[at[n - 1]] + (double)at[n - 1] * at[n - 1];
                s = (f - g) / (2. * (x - at[n - 1]));
                if (s > from[n - 1]) break;
                n--;
                s = -1e18;
            }
            at[n] = x;
            from[n++] = s;
        }
        for (int x = 0, k = 0; x < r->w; x++) {
            if (!n) { r->out[row + (size_t)x] = NEVER; if (r->at) r->at[row + (size_t)x] = -1; continue; }
            while (k + 1 < n && from[k + 1] < x) k++;
            double dx = x - at[k], dy = up[at[k]];
            size_t there = (size_t)(y + up[at[k]]) * (size_t)r->w + (size_t)at[k];
            r->out[row + (size_t)x] = (float)sqrt(dx * dx + dy * dy) - r->in_[there];
            if (r->at) r->at[row + (size_t)x] = (int)there;
        }
    }
    mem_free(at);
    mem_free(from);
}

bool fx_far(const float *in_, float level, float *out, int *at, int w, int h)
{
    int *up = malloc((size_t)w * (size_t)h * sizeof *up);
    if (!up) return false;
    Run r = { in_, level, out, up, at, w, h };
    jobs_for((w + 63) / 64, columns, &r);
    jobs_for(FX_JOBS(h), rows, &r);
    free(up);
    return true;
}

void fx_grow(const float *in_, float *out, int w, int h, float by)
{
    size_t n = (size_t)w * (size_t)h;
    if (by <= 0 || !fx_far(in_, 1e-6f, out, NULL, w, h)) { memcpy(out, in_, n * sizeof *out); return; }
    for (size_t i = 0; i < n; i++) out[i] = fclamp(by - out[i], 0, 1);
}
