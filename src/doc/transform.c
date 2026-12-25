#include "doc/transform.h"
#include "jobs/jobs.h"

#define REACH (CANVAS_MOST * 2)   /* what is taken further away than this is lost */

Affine affine_turn(Turn t, const int b[4])
{
    double sx = b[0] + b[2], sy = b[1] + b[3], w = b[2] - b[0], h = b[3] - b[1];
    /* where the corner of the turned box goes */
    double x0 = floor((sx - h) / 2), y0 = floor((sy - w) / 2);
    switch (t) {
    case TURN_FLIP_H: return (Affine){ { -1, 0, sx, 0, 1, 0 } };
    case TURN_FLIP_V: return (Affine){ { 1, 0, 0, 0, -1, sy } };
    case TURN_RIGHT: return (Affine){ { 0, -1, x0 + b[3], 1, 0, y0 - b[0] } };
    case TURN_LEFT: return (Affine){ { 0, 1, x0 - b[1], -1, 0, y0 + b[2] } };
    default: return (Affine){ { -1, 0, sx, 0, -1, sy } };
    }
}

Affine affine_about(double cx, double cy, double degrees, double sx, double sy)
{
    double a = degrees * 3.14159265358979323846 / 180, c = cos(a), s = sin(a);
    Affine o = { { c * sx, -s * sy, 0, s * sx, c * sy, 0 } };
    o.m[2] = cx - o.m[0] * cx - o.m[1] * cy;
    o.m[5] = cy - o.m[3] * cx - o.m[4] * cy;
    return o;
}

/* So that numbers do not grow: what is seen goes on being so. */
static Affine tidy(Affine a)
{
    double k = fmax(fabs(1 + a.m[8]), (fabs(a.m[6]) + fabs(a.m[7])) * 1000);
    if (!(k > 0) || !affine_bends(a.m)) return a;
    a.m[8] = (1 + a.m[8]) / k - 1;
    for (int i = 0; i < 8; i++) a.m[i] /= k;
    return a;
}

Affine affine_after(const Affine *a, const double f[static 9])
{
    const double *m = a->m;
    if (affine_bends(m) || affine_bends(f)) {
        const double p[3][3] = { { m[0], m[1], m[2] }, { m[3], m[4], m[5] }, { m[6], m[7], 1 + m[8] } }, q[3][3] = { { f[0], f[1], f[2] }, { f[3], f[4], f[5] }, { f[6], f[7], 1 + f[8] } };
        Affine o = { { 0 } };
        for (int i = 0; i < 9; i++) for (int k = 0; k < 3; k++) o.m[i] += p[i / 3][k] * q[k][i % 3];
        o.m[8] -= 1;
        return tidy(o);
    }
    return (Affine){ { m[0] * f[0] + m[1] * f[3], m[0] * f[1] + m[1] * f[4], m[0] * f[2] + m[1] * f[5] + m[2],
                       m[3] * f[0] + m[4] * f[3], m[3] * f[1] + m[4] * f[4], m[3] * f[2] + m[4] * f[5] + m[5] } };
}

bool affine_invert(const Affine *a, Affine *o)
{
    const double *m = a->m;
    if (affine_bends(m)) {
        double z = 1 + m[8], c0 = m[4] * z - m[5] * m[7], c1 = m[5] * m[6] - m[3] * z, c2 = m[3] * m[7] - m[4] * m[6], all = m[0] * c0 + m[1] * c1 + m[2] * c2;
        if (!(fabs(all) > 1e-14)) return false;
        *o = (Affine){ { c0, m[2] * m[7] - m[1] * z, m[1] * m[5] - m[2] * m[4], c1, m[0] * z - m[2] * m[6], m[2] * m[3] - m[0] * m[5], c2, m[1] * m[6] - m[0] * m[7], m[0] * m[4] - m[1] * m[3] } };
        for (int i = 0; i < 9; i++) o->m[i] /= all;
        o->m[8] -= 1;
        *o = tidy(*o);
        return true;
    }
    double d = m[0] * m[4] - m[1] * m[3];
    if (fabs(d) < 1e-9) return false;
    *o = (Affine){ { m[4] / d, -m[1] / d, (m[1] * m[5] - m[4] * m[2]) / d, -m[3] / d, m[0] / d, (m[3] * m[2] - m[0] * m[5]) / d } };
    return true;
}

Affine affine_near(const double m[static 9], double x, double y)
{
    double w = m[6] * x + m[7] * y + 1 + m[8], u, v;
    if (!affine_bends(m)) { Affine o; memcpy(o.m, m, sizeof o.m); return o; }
    if (!affine_at(m, x, y, &u, &v)) return (Affine){ { 1, 0, 0, 0, 1, 0 } };
    Affine o = { { (m[0] - u * m[6]) / w, (m[1] - u * m[7]) / w, 0, (m[3] - v * m[6]) / w, (m[4] - v * m[7]) / w, 0 } };
    o.m[2] = u - o.m[0] * x - o.m[1] * y;
    o.m[5] = v - o.m[3] * x - o.m[4] * y;
    return o;
}

bool affine_corners(const int b[4], double to[4][2], Affine *out)
{
    static const int around[4] = { 0, 1, 3, 2 };
    double w = b[2] - b[0], h = b[3] - b[1], way = 0;
    if (w <= 0 || h <= 0) return false;
    for (int i = 0; i < 4; i++) {
        const double *p = to[around[i]], *q = to[around[(i + 1) % 4]], *r = to[around[(i + 2) % 4]];
        double z = (q[0] - p[0]) * (r[1] - q[1]) - (q[1] - p[1]) * (r[0] - q[0]);
        if (!(fabs(z) > .5) || (i && (z < 0) != (way < 0))) return false;
        way = z;
    }
    /* from a square of side 1 */
    double sx = to[0][0] - to[1][0] + to[3][0] - to[2][0], sy = to[0][1] - to[1][1] + to[3][1] - to[2][1], g = 0, k = 0;
    if (fabs(sx) > 1e-9 || fabs(sy) > 1e-9) {
        double x1 = to[1][0] - to[3][0], x2 = to[2][0] - to[3][0], y1 = to[1][1] - to[3][1], y2 = to[2][1] - to[3][1], d = x1 * y2 - x2 * y1;
        g = (sx * y2 - x2 * sy) / d;
        k = (x1 * sy - sx * y1) / d;
    }
    const Affine square = { { to[1][0] - to[0][0] + g * to[1][0], to[2][0] - to[0][0] + k * to[2][0], to[0][0], to[1][1] - to[0][1] + g * to[1][1], to[2][1] - to[0][1] + k * to[2][1], to[0][1], g, k } };
    const double box[9] = { 1 / w, 0, -b[0] / w, 0, 1 / h, -b[1] / h };
    *out = affine_after(&square, box);
    return true;
}

typedef struct { const Store *from; Store *to; Affine back; bool smooth; int sub, x0, y0, w; } Work;        /* x0, y0, w: the tiles of 	o that are made */
typedef struct { const Store *s; const Block *b; int tx, ty; } Eye;     /* remembers the block it looked at */

static int down(int v) { return v >= 0 ? v / TILE : -((-v + TILE - 1) / TILE); }

static u32 look(Eye *e, int x, int y)
{
    int tx = down(x), ty = down(y);
    if (tx != e->tx || ty != e->ty) { e->tx = tx; e->ty = ty; e->b = store_get(e->s, tx, ty); }
    return e->b ? e->b->px[(y - ty * TILE) * TILE + x - tx * TILE] : 0;
}

/* Several places inside each pixel when the picture gets smaller. */
static u32 soft(const Work *w, Eye *e, int n, double dx, double dy)
{
    float sum[4] = { 0 };
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        double x = dx + (i + .5) / n, y = dy + (j + .5) / n;
        double u, v;
        if (!affine_at(w->back.m, x, y, &u, &v) || fabs(u) > 1e8 || fabs(v) > 1e8) continue;
        u -= .5;
        v -= .5;
        int iu = (int)floor(u), iv = (int)floor(v);
        float fu = (float)(u - iu), fv = (float)(v - iv);
        const float k[4] = { (1 - fu) * (1 - fv), fu * (1 - fv), (1 - fu) * fv, fu * fv };
        for (int q = 0; q < 4; q++) {
            u32 c = k[q] > 0 ? look(e, iu + (q & 1), iv + (q >> 1)) : 0;
            if (c) for (int ch = 0; ch < 4; ch++) sum[ch] += k[q] * (float)(c >> 8 * ch & 255);
        }
    }
    u32 out = 0;
    float a = sum[3] / (float)(n * n) + .5f;
    for (int ch = 0; ch < 4; ch++) out |= (u32)fclamp(sum[ch] / (float)(n * n) + .5f, 0, ch == 3 ? 255.5f : a) << 8 * ch;
    return out >> 24 ? out : 0;
}

static void put(const Work *w, int tx, int ty, Block *b)
{
    Block **at = &w->to->at[store_index(w->to, tx, ty)], *old = *at;
    *at = b;
    block_free(old);
}

/* How many places to look at inside each pixel, on a side. */
static int finer(const Affine *back) { return iclamp((int)ceil(fmax(hypot(back->m[0], back->m[3]), hypot(back->m[1], back->m[4])) - .01), 1, 8); }

static void tile(int i, void *ctx)
{
    const Work *w = ctx;
    int tx = w->x0 + i % w->w, ty = w->y0 + i / w->w;
    const double *m = w->back.m;
    /* the part of the picture that falls here; most tiles have none */
    double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
    int sub = w->sub;
    for (int q = 0; q < 4; q++) {
        double x = (tx + (q & 1)) * (double)TILE, y = (ty + (q >> 1)) * (double)TILE, u, v;
        if (!affine_at(m, x, y, &u, &v)) { x0 = y0 = -1e8; x1 = y1 = 1e8; sub = 8; continue; }
        if (affine_bends(m)) { Affine near_ = affine_near(m, x, y); sub = imax(sub, finer(&near_)); u = fmax(-1e8, fmin(1e8, u)); v = fmax(-1e8, fmin(1e8, v)); }
        x0 = fmin(x0, u); x1 = fmax(x1, u);
        y0 = fmin(y0, v); y1 = fmax(y1, v);
    }
    bool any = false;
    int from_x = (int)floor((x0 - 1) / TILE), to_x = (int)floor((x1 + 1) / TILE), from_y = (int)floor((y0 - 1) / TILE), to_y = (int)floor((y1 + 1) / TILE);
    from_x = imax(from_x, w->from->x0); to_x = imin(to_x, w->from->x0 + w->from->w - 1);
    from_y = imax(from_y, w->from->y0); to_y = imin(to_y, w->from->y0 + w->from->h - 1);
    for (int y = from_y; y <= to_y && !any; y++) for (int x = from_x; x <= to_x && !any; x++) any = store_get(w->from, x, y) != NULL;
    if (!any) { put(w, tx, ty, NULL); return; }
    Block *b = block_new();
    if (!b) return;
    Eye e = { w->from, NULL, 1 << 30, 0 };
    u32 seen = 0;
    for (int y = 0; y < TILE; y++)
        for (int x = 0; x < TILE; x++) {
            double dx = tx * (double)TILE + x, dy = ty * (double)TILE + y;
            u32 c = w->smooth ? soft(w, &e, sub, dx, dy)
                : look(&e, (int)floor(m[0] * (dx + .5) + m[1] * (dy + .5) + m[2]), (int)floor(m[3] * (dx + .5) + m[4] * (dy + .5) + m[5]));       /* only for turns, that have no perspective */
            seen |= b->px[y * TILE + x] = c;
        }
    if (!seen) block_free(b);
    put(w, tx, ty, seen ? b : NULL);
}

Store *store_affine(const Store *s, const Affine *a, bool smooth, int tw, int th)
{
    int box[4], x0 = 0, y0 = 0, x1 = tw, y1 = th;
    Work w = { .from = s, .smooth = smooth, .sub = 1 };
    if (!affine_invert(a, &w.back) || !store_bounds(s, box)) return store_new(0, 0, tw, th);
    double lx = 1e18, ly = 1e18, hx = -1e18, hy = -1e18;
    for (int q = 0; q < 4; q++) {
        double x = box[q & 1 ? 2 : 0], y = box[q & 2 ? 3 : 1], u, v;
        if (!affine_at(a->m, x, y, &u, &v)) { u = q & 1 ? REACH : -REACH; v = q & 2 ? REACH : -REACH; }
        lx = fmin(lx, u); hx = fmax(hx, u);
        ly = fmin(ly, v); hy = fmax(hy, v);
    }
#define LIMIT(v) fmax(-REACH, fmin(REACH, v))
    x0 = imin(x0, down((int)LIMIT(floor(lx)) - 1)); x1 = imax(x1, down((int)LIMIT(ceil(hx)) + 1) + 1);
    y0 = imin(y0, down((int)LIMIT(floor(ly)) - 1)); y1 = imax(y1, down((int)LIMIT(ceil(hy)) + 1) + 1);
#undef LIMIT
    w.sub = affine_bends(w.back.m) ? 1 : finer(&w.back);        /* in perspective each tile has its own */
    w.to = store_new(x0, y0, x1 - x0, y1 - y0);
    w.x0 = x0;
    w.y0 = y0;
    w.w = x1 - x0;
    jobs_for(w.to->w * w.to->h, tile, &w);
    return w.to;
}

void store_affine_again(const Store *s, Store *to, const Affine *a, bool smooth, const int box[4])
{
    Work w = { .from = s, .to = to, .smooth = smooth };
    if (!affine_invert(a, &w.back)) return;
    w.sub = affine_bends(w.back.m) ? 1 : finer(&w.back);        /* in perspective each tile has its own */
    w.x0 = imax(to->x0, down(box[0]));
    w.y0 = imax(to->y0, down(box[1]));
    int x1 = imin(to->x0 + to->w, down(box[2] - 1) + 1), y1 = imin(to->y0 + to->h, down(box[3] - 1) + 1);
    if (x1 <= w.x0 || y1 <= w.y0) return;
    w.w = x1 - w.x0;
    jobs_for(w.w * (y1 - w.y0), tile, &w);
}
