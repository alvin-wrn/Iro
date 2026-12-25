#include "analysis/weight.h"
#include "jobs/jobs.h"

#define FLOOR .03f              /* less than that is noise */
#define WARM .87f               /* the hue of what is warmest, in radians: orange */

static int cell_of(const Dot *d)
{
    int c = (int)(d->v[3] * 2 * 3.99f);
    static const float lo[3] = { 0, -.35f, -.35f }, size[3] = { 1.001f, .7f, .7f };
    for (int i = 0; i < 3; i++) c = c * 14 + iclamp((int)((d->v[i] - lo[i]) / size[i] * 14), 0, 13);
    return c;
}

/* The colour there is most of. What is at the edges counts four times. */
static Dot ground_of(const Look *l)
{
    typedef struct { double n, v[4]; } Cell;
    const int cells = 4 * 14 * 14 * 14, edge = imax(1, imin(l->w, l->h) / 16);
    Cell *all = mem_alloc((size_t)cells * sizeof *all);
    int best = 0;
    for (int y = 0; y < l->h; y++) for (int x = 0; x < l->w; x++) {
        const Dot *d = &l->dot[y * l->w + x];
        Cell *c = &all[cell_of(d)];
        double n = x < edge || y < edge || x >= l->w - edge || y >= l->h - edge ? 4 : 1;
        c->n += n;
        for (int i = 0; i < 4; i++) c->v[i] += d->v[i] * n;
    }
    for (int i = 1; i < cells; i++) if (all[i].n > all[best].n) best = i;
    Dot o;
    for (int i = 0; i < 4; i++) o.v[i] = (float)(all[best].v[i] / all[best].n);
    mem_free(all);
    return o;
}

typedef struct { const Look *l; Dot ground; Dot *around[3]; float *out; } Run;

static void weigh_row(int y, void *ctx)
{
    const Run *r = ctx;
    const float chroma = hypotf(r->ground.v[1], r->ground.v[2]);
    for (int x = 0; x < r->l->w; x++) {
        int i = y * r->l->w + x;
        const Dot *d = &r->l->dot[i];
        float away = fclamp((dot_far(d, &r->ground) - FLOOR) / .8f, 0, 1), near_ = 0;
        for (int k = 0; k < 3; k++) near_ += fclamp((dot_far(d, &r->around[k][i]) - FLOOR) / .5f, 0, 1) / 3;
        float c = hypotf(d->v[1], d->v[2]), warm = c > 0 ? cosf(atan2f(d->v[2], d->v[1]) - WARM) : 0;
        float vivid = fclamp((c - chroma - .02f) / .25f, 0, 1) * (1 + .3f * warm) / 1.3f;
        r->out[i] = .6f * powf(away, .8f) + .25f * near_ + .15f * vivid;
    }
}

void weight_make(Weight *o, const Look *l)
{
    static const float size[3] = { .012f, .04f, .1f };
    size_t n = (size_t)l->w * (size_t)l->h;
    int side = imax(l->w, l->h);
    *o = (Weight){ .w = l->w, .h = l->h, .x = .5, .y = .5, .left = .5, .top = .5, .map = mem_alloc(n * sizeof(float)) };
    Run r = { l, ground_of(l), { NULL, NULL, NULL }, o->map };
    for (int k = 0; k < 3; k++) {
        r.around[k] = mem_alloc(n * sizeof(Dot));
        memcpy(r.around[k], l->dot, n * sizeof(Dot));
        look_blur(r.around[k], l->w, l->h, imax(1, (int)((float)side * size[k] + .5f)));
    }
    jobs_for(l->h, weigh_row, &r);
    for (int k = 0; k < 3; k++) mem_free(r.around[k]);

    double sum = 0, sx = 0, sy = 0, left = 0, top = 0, far_ = 0;
    float most = 0;
    for (int y = 0; y < l->h; y++) for (int x = 0; x < l->w; x++) {
        double v = o->map[y * l->w + x], px = (x + .5) / l->w, py = (y + .5) / l->h;
        most = fmax2(most, (float)v);
        sum += v;
        sx += v * px;
        sy += v * py;
        left += v * fclamp((float)(l->w / 2. - x), 0, 1);
        top += v * fclamp((float)(l->h / 2. - y), 0, 1);
    }
    if (most < .02f || sum <= 0) { memset(o->map, 0, n * sizeof(float)); return; }
    o->any = true;
    o->x = sx / sum;
    o->y = sy / sum;
    o->lean_x = o->x * 2 - 1;
    o->lean_y = o->y * 2 - 1;
    o->left = left / sum;
    o->top = top / sum;
    for (int y = 0; y < l->h; y++) for (int x = 0; x < l->w; x++) {
        double dx = (x + .5) - o->x * l->w, dy = (y + .5) - o->y * l->h;
        far_ += o->map[y * l->w + x] * (dx * dx + dy * dy);
        o->map[y * l->w + x] /= most;
    }
    o->spread = sqrt(far_ / sum) / (hypot(l->w, l->h) / 2);
}

void weight_free(Weight *o) { mem_free(o->map); o->map = NULL; }
