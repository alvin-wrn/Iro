/* How far each pixel is from what is covered, exactly, and with it a wider shape. The
   pixels of the edge, half covered, say where in them the edge is. */
#include "fx/work.h"
#include "jobs/jobs.h"

#define NEVER 1000000

typedef struct { const float *in_; float *out; int *up; int w, h; float by; } Run;       /* up: rows to the closest one in its column, with sign */

static void columns(int i, void *ctx)
{
    const Run *r = ctx;
    int x0 = i * 64, x1 = imin(r->w, x0 + 64);
    for (int y = 0; y < r->h; y++) for (int x = x0; x < x1; x++) {
        size_t k = (size_t)y * (size_t)r->w + (size_t)x;
        r->up[k] = r->in_[k] > 0 ? 0 : y ? imax(r->up[k - (size_t)r->w] - 1, -NEVER) : -NEVER;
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
        const int *up = r->up + (size_t)y * (size_t)r->w;
        float *o = r->out + (size_t)y * (size_t)r->w;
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
            if (!n) { o[x] = 0; continue; }
            while (k + 1 < n && from[k + 1] < x) k++;
            double dx = x - at[k], dy = up[at[k]];
            float edge = r->in_[(size_t)(y + up[at[k]]) * (size_t)r->w + (size_t)at[k]];
            o[x] = fclamp(r->by + edge - (float)sqrt(dx * dx + dy * dy), 0, 1);
        }
    }
    mem_free(at);
    mem_free(from);
}

void fx_grow(const float *in_, float *out, int w, int h, float by)
{
    int *up = malloc((size_t)w * (size_t)h * sizeof *up);
    if (by <= 0 || !up) { free(up); if (in_ != out) memcpy(out, in_, (size_t)w * (size_t)h * sizeof *out); return; }
    Run r = { in_, out, up, w, h, by };
    jobs_for((w + 63) / 64, columns, &r);
    jobs_for(FX_JOBS(h), rows, &r);
    free(up);
}
