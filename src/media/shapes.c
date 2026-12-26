/* The drawing of a vector layer into pixels, at the size that is asked for. */
#include "doc/shape.h"
#include "doc/transform.h"
#include "gfx/raster.h"
#include "jobs/jobs.h"
#include "media/media.h"

typedef struct { Path path; double box[4]; u32 color; } Part;          /* already on the canvas */
typedef struct { Store *to; const Part *part; } Fill;

static void place(Part *t, const double m[static 9])
{
    t->box[0] = t->box[1] = 1e300;
    t->box[2] = t->box[3] = -1e300;
    for (int i = 0; i < t->path.pt.n; i++) {
        Pt *q = &t->path.pt.v[i];
        double x, y;
        if (!affine_at(m, q->x, q->y, &x, &y)) { path_reset(&t->path, 1); return; }         /* it goes behind */
        x = fmax(-1e7, fmin(1e7, x));
        y = fmax(-1e7, fmin(1e7, y));
        *q = (Pt){ (float)x, (float)y };
        t->box[0] = fmin(t->box[0], x); t->box[1] = fmin(t->box[1], y);
        t->box[2] = fmax(t->box[2], x); t->box[3] = fmax(t->box[3], y);
    }
}

static void fill(int i, void *ctx)
{
    const Fill *f = ctx;
    Store *s = f->to;
    int left = (s->x0 + i % s->w) * TILE, top = (s->y0 + i / s->w) * TILE;
    u8 *mask = NULL;
    Block *b = NULL;
    for (int k = 0; k < 2; k++) {
        const Part *t = &f->part[k];
        if (!t->path.pt.n) continue;
        int x0 = (int)fmax(floor(t->box[0]), left), y0 = (int)fmax(floor(t->box[1]), top), x1 = (int)fmin(ceil(t->box[2]), left + TILE), y1 = (int)fmin(ceil(t->box[3]), top + TILE);
        if (x0 >= x1 || y0 >= y1) continue;
        if (!mask) mask = mem_alloc(TILE * TILE); else memset(mask, 0, TILE * TILE);
        raster_fill(&t->path, 1, 1, (float)-x0, (float)-y0, (Mask){ mask + (y0 - top) * TILE + (x0 - left), x1 - x0, y1 - y0, TILE });
        for (int q = 0; q < TILE * TILE; q++) {
            u32 a = mask[q];
            if (!a) continue;
            if (!b && !(b = block_new())) { mem_free(mask); return; }
            u32 on = 0, under = b->px[q];
            for (int sh = 0; sh < 32; sh += 8) {
                u32 v = sh == 24 ? 255 : t->color >> sh & 255;
                on |= ((v * a + (under >> sh & 255) * (255 - a) + 127) / 255) << sh;
            }
            b->px[q] = on;
        }
    }
    s->at[i] = b;
    mem_free(mask);
}

Store *shapes_draw(const Origin *o, int tw, int th, const int *only)
{
    Part part[2] = { { .color = o->color }, { .color = o->ink } };
    const double *m = o->m;
    double box[4] = { 0, 0, tw * TILE, th * TILE }, most = fmax(hypot(m[0], m[3]), hypot(m[1], m[4]));
    if (affine_bends(m)) {              /* where it is seen the biggest */
        double b[4];
        const Form *f = origin_shape(o);
        if (f && form_box(f, b)) for (int i = 0; i < 4; i++) {
            Affine near_ = affine_near(m, b[i & 1 ? 2 : 0], b[i & 2 ? 3 : 1]);
            most = fmax(most, fmax(hypot(near_.m[0], near_.m[3]), hypot(near_.m[1], near_.m[4])));
        }
    }
    float tol = (float)(.05 / fmax(most, 1e-9));
    path_reset(&part[0].path, tol);
    path_reset(&part[1].path, tol);
    shape_filled(o, tol, &part[0].path);
    shape_lined(o, tol, &part[1].path);
    for (int k = 0; k < 2; k++) {
        place(&part[k], m);
        if (!part[k].path.pt.n) continue;
        for (int i = 0; i < 2; i++) {   /* what is far away is not kept: nobody will come to see it */
            box[i] = fmin(box[i], fmax(part[k].box[i], -CANVAS_MOST));
            box[i + 2] = fmax(box[i + 2], fmin(part[k].box[i + 2], 2 * CANVAS_MOST));
        }
    }
    if (only) for (int i = 0; i < 4; i++) box[i] = only[i];
    int x0 = (int)floor(box[0] / TILE), y0 = (int)floor(box[1] / TILE), x1 = (int)ceil(box[2] / TILE), y1 = (int)ceil(box[3] / TILE);
    Store *s = store_new(x0, y0, x1 - x0, y1 - y0);
    if (part[0].path.pt.n || part[1].path.pt.n) jobs_for(s->w * s->h, fill, &(Fill){ s, part });
    path_free(&part[0].path);
    path_free(&part[1].path);
    return s;
}
