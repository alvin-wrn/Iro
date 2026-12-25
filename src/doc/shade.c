#include "doc/shade.h"
#include "doc/part.h"
#include "doc/pieces.h"
#include "doc/stamp.h"
#include "gfx/trace.h"
#include "jobs/jobs.h"

#define FAINT 3                         /* less than this of 255 is nothing */
#define LEAST .2f                       /* with less of it inside, a point would only make the shape seem larger */
#define LIKE .035                       /* as apart as this it is seen as the same shape */

typedef struct { const Store *from; Shade *to; } Taking;

static void row(int y, void *ctx)
{
    const Taking *t = ctx;
    Shade *s = t->to;
    const int *b = s->box;
    double ky = (double)(b[3] - b[1]) / s->h, kx = (double)(b[2] - b[0]) / s->w;
    int y0 = b[1] + (int)(y * ky), y1 = imax(y0 + 1, b[1] + (int)((y + 1) * ky));
    for (int x = 0; x < s->w; x++) {
        int x0 = b[0] + (int)(x * kx), x1 = imax(x0 + 1, b[0] + (int)((x + 1) * kx)), all = (x1 - x0) * (y1 - y0);
        i64 sum = 0, in = 0;
        for (int py = y0; py < y1; py++) for (int px = x0; px < x1;) {
            const Block *q = store_get(t->from, px >> 8, py >> 8);
            int end = imin(x1, ((px >> 8) + 1) * TILE);
            for (; q && px < end; px++) { u32 a = q->px[(py & 255) * TILE + (px & 255)] >> 24; if (a >= FAINT) { sum += a; in++; } }
            px = end;
        }
        s->much[y * s->w + x] = (float)((double)sum / 255 / all);
        s->has[y * s->w + x] = (float)((double)in / all);
    }
}

bool shade_take(const Canvas *c, const Layer *l, double aspect, Shade *s)
{
    const Store *from = layer_seen(l);
    Store *cut = NULL;
    memset(s, 0, sizeof *s);
    s->aspect = aspect;
    for (int i = 0; i < 2; i++) {
        const Cover *m = i ? c->selected : layer_mask(l);
        if (!m) continue;
        Store *less = part_take(from, m, false);
        store_free(cut);
        from = cut = less;
    }
    if (store_bounds(from, s->box)) {
        int w = s->box[2] - s->box[0], h = s->box[3] - s->box[1], most = imax(w, h);
        double k = fmin(1, (double)SHADE_MOST / most);
        s->w = imax(1, (int)(w * k + .5));
        s->h = imax(1, (int)(h * k + .5));
        s->much = mem_alloc((size_t)s->w * (size_t)s->h * sizeof *s->much);
        s->has = mem_alloc((size_t)s->w * (size_t)s->h * sizeof *s->has);
        jobs_for(s->h, row, &(Taking){ from, s });
    }
    store_free(cut);
    return s->w > 0;
}

void shade_free(Shade *s) { mem_free(s->much); mem_free(s->has); memset(s, 0, sizeof *s); }

Nib *shade_nib(const Shade *s, int columns, int rows)
{
    Nib *n = nib_new(columns, rows);
    double kx = (double)s->w / n->w, ky = (double)s->h / n->h;
    for (int y = 0; y < n->h; y++) for (int x = 0; x < n->w; x++) {
        double x0 = x * kx, x1 = x0 + kx, y0 = y * ky, y1 = y0 + ky, has = 0, much = 0;
        for (int j = (int)y0; j < s->h && j < y1; j++) for (int i = (int)x0; i < s->w && i < x1; i++) {
            double part = (fmin(x1, i + 1) - fmax(x0, i)) * (fmin(y1, j + 1) - fmax(y0, j));
            if (part <= 0) continue;
            has += part * s->has[j * s->w + i];
            much += part * s->much[j * s->w + i];
        }
        if (has >= kx * ky * LEAST) n->at[y * n->w + x] = (u8)fmin(255, fmax(1, much / (kx * ky) * 255 + .5));
    }
    nib_settle(n);
    return n;
}

double shade_half(const Shade *s) { return fmax((s->box[2] - s->box[0]) * s->aspect, s->box[3] - s->box[1]) / 2; }

double shade_apart(const Shade *s, const Nib *n)
{
    /* the places are a few to a side: it is asked for many sizes */
    int w = imin(s->w, 192), h = imin(s->h, 192);
    double all = 0, apart = 0;
    Stamp st = { 0 };
    if (n->form) stamp_make(&st, (Nib *)n, 160);
    double half = shade_half(s), rx = (s->box[2] - s->box[0]) * s->aspect / half, ry = (s->box[3] - s->box[1]) / half, wide = fmax(1e-9, nib_wide(n)), cx = n->x0 + n->cx * n->cell, cy = n->y0 + n->cy * n->cell;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float u = ((float)x + .5f) / (float)w, v = ((float)y + .5f) / (float)h, paints;
        float in = 1;
        if (n->form) paints = stamp_at(&st, (float)(((u - .5) * rx - cx) / wide), (float)(((v - .5) * ry - cy) / wide));
        else in = nib_field(n, u * (float)n->w, v * (float)n->h, NULL, &paints);
        float is = s->much[imin(s->h - 1, (int)(v * (float)s->h)) * s->w + imin(s->w - 1, (int)(u * (float)s->w))];
        all += is;
        apart += fabsf((in > NIB_EDGE ? paints : 0) - is);
    }
    stamp_free(&st);
    return all > 0 ? apart / all : 0;
}

/* ---- with curves ---- */

/* How much of each place is in it, whatever its opacity: next to what is about as opaque as it, all; at the
   edge of something, the part that is covered. */
static float *covered(const Shade *s)
{
    float *v = mem_alloc((size_t)s->w * (size_t)s->h * sizeof *v), faint = 0;
    /* where something soft ends there are only a few steps of opacity left, and its edge would tremble with them */
    for (int i = 0; i < s->w * s->h; i++) faint = fmax2(faint, s->much[i] * .04f);
    for (int y = 0; y < s->h; y++) for (int x = 0; x < s->w; x++) {
        float most = 0, is = fmax2(0, s->much[y * s->w + x] - faint);
        for (int j = imax(0, y - 1); j <= imin(s->h - 1, y + 1); j++) for (int i = imax(0, x - 1); i <= imin(s->w - 1, x + 1); i++) most = fmax2(most, s->much[j * s->w + i] - faint);
        v[y * s->w + x] = is > 0 ? is / most : 0;
    }
    return v;
}

Nib *shade_curved(const Shade *s, double tol)
{
    double half = shade_half(s), kx = (s->box[2] - s->box[0]) * s->aspect / s->w / half, ky = (double)(s->box[3] - s->box[1]) / s->h / half, dx = -kx * s->w / 2, dy = -ky * s->h / 2;
    float *v = covered(s);
    Form *f = form_new(NULL);
    Path p = { .keep = true };
    path_reset(&p, .01f);
    trace_edges(v, s->w, s->h, .5f, (float)tol, &p);
    form_take(f, &p, kx, ky, dx, dy);
    pieces_arrange(f);
    path_free(&p);
    /* what each place paints, without what only its edge leaves out */
    float least = 1;
    for (int i = 0; i < s->w * s->h; i++) if (v[i] > .9f) least = fmin2(least, s->much[i]);
    Nib *tones = NULL;
    if (least < .995f) {
        double cell = 2. / 128;
        tones = nib_new((int)ceil(kx * s->w / cell - 1e-6), (int)ceil(ky * s->h / cell - 1e-6));
        tones->x0 = dx;
        tones->y0 = dy;
        tones->cell = cell;
        for (int y = 0; y < tones->h; y++) for (int x = 0; x < tones->w; x++) {
            int x0 = iclamp((int)(x * cell / kx), 0, s->w - 1), x1 = iclamp((int)ceil((x + 1) * cell / kx), x0 + 1, s->w), y0 = iclamp((int)(y * cell / ky), 0, s->h - 1), y1 = iclamp((int)ceil((y + 1) * cell / ky), y0 + 1, s->h);
            double much = 0, all = 0;
            for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) if (v[j * s->w + i] > .7f) { much += s->much[j * s->w + i]; all++; }
            if (all) tones->at[y * tones->w + x] = (u8)fmin(255, fmax(1, much / all * 255 + .5));
        }
    }
    mem_free(v);
    Nib *n = nib_curved(f, tones);
    nib_free(tones);
    return n;
}

static void as_long(const Shade *s, int n, int *columns, int *rows)
{
    double w = (s->box[2] - s->box[0]) * s->aspect, h = s->box[3] - s->box[1], k = n / fmax(w, h);
    *columns = iclamp((int)(w * k + .5), 1, NIB_MOST);
    *rows = iclamp((int)(h * k + .5), 1, NIB_MOST);
}

double shade_reach(const Shade *s, const Nib *n) { return n->form ? nib_wide(n) * shade_half(s) : n->reach * (s->box[3] - s->box[1]) / n->h; }

typedef struct { const Shade *s; double apart[32]; } Trying;
static const int sizes[] = { 8, 12, 16, 20, 24, 32, 40, 48, 64, 80, 96, 128, 160, 192, 256 };

static void one(int i, void *ctx)
{
    Trying *t = ctx;
    int w, h;
    as_long(t->s, sizes[i], &w, &h);
    Nib *n = shade_nib(t->s, w, h);
    t->apart[i] = shade_apart(t->s, n);
    nib_free(n);
}

void shade_points(const Shade *s, int *columns, int *rows)
{
    Trying t = { .s = s };
    int most = imax(s->w, s->h), many = 0;
    if (most <= sizes[0]) { *columns = s->w; *rows = s->h; return; }          /* a point for each pixel */
    while (many < COUNT(sizes) && sizes[many] <= most) many++;
    jobs_for(many, one, &t);
    /* what no number of points gets right is as good as it can be long before the last one */
    double best = 1e9;
    for (int i = 0; i < many; i++) best = fmin(best, t.apart[i]);
    int k = 0;
    while (k + 1 < many && t.apart[k] > fmax(LIKE, best * 1.25)) k++;
    as_long(s, sizes[k], columns, rows);
}
