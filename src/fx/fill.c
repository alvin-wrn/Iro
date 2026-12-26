/* A colour or a gradient over what there is. */
#include "doc/blend.h"
#include "doc/fill.h"
#include "fx/work.h"
#include "jobs/jobs.h"

#define FINE 2048

typedef struct { Piece *p; double m[6]; FillShape shape; Blend how; float opacity, look[FINE + 2][4]; } Run;

static void rows(int i, void *ctx)
{
    const Run *r = ctx;
    const Piece *p = r->p;
    for (int y = i * FX_ROWS; y < imin(p->h, (i + 1) * FX_ROWS); y++) {
        float *o = p->px + (size_t)y * (size_t)p->w * 4;
        double cx = p->x + .5, cy = p->y + y + .5;
        for (int x = 0; x < p->w; x++, o += 4) {
            float a = o[3], under[3], got[3];
            if (a <= 0) continue;
            double px = cx + x;
            float t = fclamp(fill_way(r->shape, (float)(r->m[0] * px + r->m[1] * cy + r->m[2]), (float)(r->m[3] * px + r->m[4] * cy + r->m[5])), 0, 1) * FINE;
            int q = (int)t;
            const float *l = r->look[q], *n = r->look[q + 1];
            float own[4];
            t -= (float)q;
            for (int c = 0; c < 4; c++) own[c] = l[c] + (n[c] - l[c]) * t;
            float k = own[3] * r->opacity;
            if (k <= 0) continue;
            for (int c = 0; c < 3; c++) under[c] = fmin2(1, o[c] / a);
            blend_one(r->how, under, own, got);
            for (int c = 0; c < 3; c++) o[c] = (under[c] + (got[c] - under[c]) * k) * a;
        }
    }
}

void fx_fill(Piece *p, const Fx *f)
{
    Run *r = malloc(sizeof *r);
    if (!r) return;
    double box[4];
    r->p = p;
    r->shape = (FillShape)f->v[FILL_SHAPE];
    r->how = (Blend)f->v[FILL_BLEND];
    r->opacity = f->v[FILL_OPACITY] / 100;
    for (int k = 0; k < 4; k++) box[k] = (FillFrame)f->v[FILL_FRAME] == FILL_CANVAS ? p->page[k] : p->shape[k];
    fill_place(f, box, r->m);
    for (int i = 0; i < FINE + 2; i++) fill_at(f, (float)i / FINE, r->look[i]);
    jobs_for(FX_JOBS(p->h), rows, r);
    free(r);
}
