/* Levels: the same curve for the three colours, as they are seen. */
#include "fx/work.h"
#include "jobs/jobs.h"

#define FINE 4096

typedef struct { Piece *p; float curve[FINE + 2]; } Run;

static void rows(int i, void *ctx)
{
    const Run *r = ctx;
    const Piece *p = r->p;
    for (int y = i * FX_ROWS; y < imin(p->h, (i + 1) * FX_ROWS); y++) {
        float *o = p->px + (size_t)y * (size_t)p->w * 4;
        for (int x = 0; x < p->w; x++, o += 4) {
            float a = o[3];
            if (a <= 0) continue;
            for (int c = 0; c < 3; c++) {
                float k = fclamp(o[c] / a, 0, 1) * FINE;
                int n = (int)k;
                o[c] = (r->curve[n] + (r->curve[n + 1] - r->curve[n]) * (k - (float)n)) * a;
            }
        }
    }
}

void fx_levels(Piece *p, const Fx *f)
{
    Run *r = mem_alloc(sizeof *r);
    float black = f->v[LEVELS_BLACK] / 255, white = fmax2(f->v[LEVELS_WHITE] / 255, black + 1.f / 255);
    float lo = f->v[LEVELS_DARKEST] / 255, hi = f->v[LEVELS_LIGHTEST] / 255;         /* the other way round, it is a negative */
    r->p = p;
    for (int i = 0; i < FINE + 2; i++) r->curve[i] = lo + (hi - lo) * powf(fclamp(((float)i / FINE - black) / (white - black), 0, 1), 1 / f->v[LEVELS_MIDDLE]);
    jobs_for(FX_JOBS(p->h), rows, r);
    mem_free(r);
}
