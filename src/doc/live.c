#include "doc/live.h"
#include "jobs/jobs.h"

/* Does each pixel fall on another one? */
static bool exact(const double m[6])
{
    for (int i = 0; i < 6; i++) if (m[i] != floor(m[i])) return false;
    return fabs(m[0] * m[4] - m[1] * m[3]) == 1;
}

static void whole(double m[6])
{
    for (int i = 0; i < 6; i++) if (i % 3 < 2) { double n = floor(m[i] + .5); if (fabs(m[i] - n) < 1e-12) m[i] = n; }
    double like[6] = { m[0], m[1], 0, m[3], m[4], 0 };
    if (exact(like)) { m[2] = floor(m[2] + .5); m[5] = floor(m[5] + .5); }
}

static void matrix(Live *v)
{
    Affine a = affine_about(v->px, v->py, v->angle, v->flip ? -v->size : v->size, v->size);
    a.m[2] += v->x;
    a.m[5] += v->y;
    memcpy(v->m, a.m, sizeof v->m);
    whole(v->m);
}

void live_set(Live *v, const double m[6])
{
    double det = m[0] * m[4] - m[1] * m[3], angle = atan2(det < 0 ? -m[3] : m[3], det < 0 ? -m[0] : m[0]) * 180 / 3.14159265358979323846;
    v->flip = det < 0;
    v->size = fmin(100, fmax(.01, sqrt(fabs(det))));
    if (fabs(v->size - 1) < 1e-9) v->size = 1;
    v->angle = floor(angle * 1e9 + .5) / 1e9;
    v->x = m[0] * v->px + m[1] * v->py + m[2] - v->px;
    v->y = m[3] * v->px + m[4] * v->py + m[5] - v->py;
    v->axis = 0;
    matrix(v);
}

void live_carry(Live *v, const Affine *a)
{
    Affine back, m;
    if (v->axis || !affine_invert(a, &back)) return;
    double x = v->px, y = v->py;
    m = affine_after(a, v->m);
    m = affine_after(&m, back.m);
    v->px = a->m[0] * x + a->m[1] * y + a->m[2];
    v->py = a->m[3] * x + a->m[4] * y + a->m[5];
    live_set(v, m.m);
}

Affine live_back(const Live *v)
{
    Affine a, back = { { 1, 0, 0, 0, 1, 0 } };
    memcpy(a.m, v->m, sizeof a.m);
    affine_invert(&a, &back);
    return back;
}

static bool reflect(const Guide *g, double aspect, double m[6])
{
    double at = 0;
    char axis = guide_axis(g, &at);
    if (g->shape != GUIDE_LINE) return false;
    if (axis) {
        const double over[2][9] = { { 1, 0, 0, 0, -1, 2 * at }, { -1, 0, 2 * at, 0, 1, 0 } };
        memcpy(m, over[axis == 'x'], sizeof over[0]);
    } else {
        double a = g->angle * 3.14159265358979323846 / 90, c = cos(a), s = sin(a);
        m[0] = c; m[1] = -s / aspect; m[3] = -s * aspect; m[4] = -c;
        m[2] = g->x - m[0] * g->x - m[1] * g->y;
        m[5] = g->y - m[3] * g->x - m[4] * g->y;
    }
    whole(m);
    return true;
}

void live_place(Canvas *c, double aspect)
{
    for (int i = 0; i < c->layer.n; i++) {
        Live *v = &c->layer.v[i].live;
        if (!v->of) continue;
        int of = canvas_find_layer(c, v->of), g = v->axis ? canvas_find_guide(c, v->axis) : -1;
        if (of < 0 || c->layer.v[of].live.of) { v->of = 0; continue; }
        double m[9] = { 0 };
        if (g >= 0 && reflect(&c->guide.v[g], aspect, m)) memcpy(v->m, m, sizeof m);
        else if (v->axis) { memcpy(m, v->m, sizeof m); live_set(v, m); }        /* the guide is gone: it stays there */
        else matrix(v);
    }
}

void live_make(Canvas *c)
{
    for (int i = 0; i < c->layer.n; i++) {
        Layer *l = &c->layer.v[i];
        int of = l->live.of ? canvas_find_layer(c, l->live.of) : -1;
        if (of < 0) {
            store_free(l->made.store);
            cover_free(l->made.mask);
            memset(&l->made, 0, sizeof l->made);
            continue;
        }
        const Layer *s = &c->layer.v[of];
        bool moved = memcmp(l->made.m, l->live.m, sizeof l->made.m) != 0, again = l->made.store != s->store || moved;
        Affine a;
        memcpy(a.m, l->live.m, sizeof a.m);
        if (again) {
            store_free(l->store);
            l->store = store_affine(s->store, &a, !exact(a.m), c->tw, c->th);
            store_free(l->made.store);
            l->made.store = store_ref(s->store);
        }
        if (moved || l->made.mask != s->mask) {
            Cover *m = cover_move(s->mask, a.m, !exact(a.m), c->tw, c->th);
            cover_free(l->mask);
            l->mask = m;
            cover_free(l->made.mask);
            l->made.mask = cover_ref(s->mask);
        }
        if (again || !effects_same(l->fx, s->fx)) { store_free(l->shown); l->shown = NULL; }
        Effects *fx = effects_ref(s->fx);
        effects_free(l->fx);
        l->fx = fx;
        origin_free(l->origin);
        l->origin = NULL;
        l->mask_off = s->mask_off;
        l->on_mask = false;
        l->keep_alpha = s->keep_alpha;
        l->twins = 0;
        memcpy(l->made.m, l->live.m, sizeof l->made.m);
    }
}

void live_again(const Canvas *c, const Layer *l, const int from[4], int box[4])
{
    int of = canvas_find_layer(c, l->live.of);
    double lx = 1e18, ly = 1e18, hx = -1e18, hy = -1e18;
    Affine a;
    memcpy(a.m, l->live.m, sizeof a.m);
    for (int q = 0; q < 4; q++) {
        double x = from[q & 1 ? 2 : 0], y = from[q & 2 ? 3 : 1], u = a.m[0] * x + a.m[1] * y + a.m[2], v = a.m[3] * x + a.m[4] * y + a.m[5];
        lx = fmin(lx, u); hx = fmax(hx, u);
        ly = fmin(ly, v); hy = fmax(hy, v);
    }
    const Store *s = l->store;
    double most[4] = { s->x0 * TILE, s->y0 * TILE, (s->x0 + s->w) * TILE, (s->y0 + s->h) * TILE }, all[4] = { floor(lx) - 1, floor(ly) - 1, ceil(hx) + 1, ceil(hy) + 1 };
    for (int i = 0; i < 4; i++) box[i] = (int)(i < 2 ? fmax(all[i], most[i]) : fmin(all[i], most[i]));
    if (of >= 0 && box[0] < box[2] && box[1] < box[3]) store_affine_again(c->layer.v[of].store, l->store, &a, !exact(a.m), box);
}
