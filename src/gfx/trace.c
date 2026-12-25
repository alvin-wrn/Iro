#include "gfx/trace.h"

#define LOOK 4.f                        /* how far to each side a corner is looked for, in places */
#define BEND .8f                        /* radians: a turn like this in that way is a corner */

typedef struct { double x, y; } V2;
static V2 less(V2 a, V2 b) { return (V2){ a.x - b.x, a.y - b.y }; }
static double dot(V2 a, V2 b) { return a.x * b.x + a.y * b.y; }
static V2 unit(V2 a) { double l = hypot(a.x, a.y); return l > 1e-12 ? (V2){ a.x / l, a.y / l } : (V2){ 1, 0 }; }

/* ---- curves through many points (Schneider, "An algorithm for automatically fitting digitized curves") ---- */

static V2 on_cubic(const V2 c[4], double t)
{
    double u = 1 - t, a = u * u * u, b = 3 * u * u * t, d = 3 * u * t * t, e = t * t * t;
    return (V2){ a * c[0].x + b * c[1].x + d * c[2].x + e * c[3].x, a * c[0].y + b * c[1].y + d * c[2].y + e * c[3].y };
}

/* The handles, along those two ways, that leave the points as near as they can be. */
static void handles(const V2 *p, const double *u, int n, V2 a, V2 b, V2 c[4])
{
    double m[2][2] = { { 0 } }, r[2] = { 0 }, far_ = hypot(p[n - 1].x - p[0].x, p[n - 1].y - p[0].y);
    for (int i = 0; i < n; i++) {
        double t = u[i], s = 1 - t, b1 = 3 * s * s * t, b2 = 3 * s * t * t, b0 = s * s * s + b1, b3 = t * t * t + b2;
        V2 x = { a.x * b1, a.y * b1 }, y = { b.x * b2, b.y * b2 }, d = { p[i].x - p[0].x * b0 - p[n - 1].x * b3, p[i].y - p[0].y * b0 - p[n - 1].y * b3 };
        m[0][0] += dot(x, x);
        m[0][1] += dot(x, y);
        m[1][1] += dot(y, y);
        r[0] += dot(x, d);
        r[1] += dot(y, d);
    }
    double det = m[0][0] * m[1][1] - m[0][1] * m[0][1], l = 0, q = 0;
    if (fabs(det) > 1e-12) { l = (r[0] * m[1][1] - r[1] * m[0][1]) / det; q = (m[0][0] * r[1] - m[0][1] * r[0]) / det; }
    if (l < far_ * 1e-3 || q < far_ * 1e-3 || l > far_ * 4 || q > far_ * 4) l = q = far_ / 3;
    c[0] = p[0];
    c[3] = p[n - 1];
    c[1] = (V2){ p[0].x + a.x * l, p[0].y + a.y * l };
    c[2] = (V2){ p[n - 1].x + b.x * q, p[n - 1].y + b.y * q };
}

static double worst(const V2 *p, const double *u, int n, const V2 c[4], int *at)
{
    double most = 0;
    *at = n / 2;
    for (int i = 1; i + 1 < n; i++) {
        V2 d = less(on_cubic(c, u[i]), p[i]);
        double e = dot(d, d);
        if (e > most) { most = e; *at = i; }
    }
    return sqrt(most);
}

/* Each point to the place of the curve that is nearer to it. */
static void better(const V2 *p, double *u, int n, const V2 c[4])
{
    for (int i = 1; i + 1 < n; i++) {
        double t = u[i], s = 1 - t;
        V2 d = less(on_cubic(c, t), p[i]);
        V2 v = { 3 * (s * s * (c[1].x - c[0].x) + 2 * s * t * (c[2].x - c[1].x) + t * t * (c[3].x - c[2].x)), 3 * (s * s * (c[1].y - c[0].y) + 2 * s * t * (c[2].y - c[1].y) + t * t * (c[3].y - c[2].y)) };
        V2 w = { 6 * (s * (c[2].x - 2 * c[1].x + c[0].x) + t * (c[3].x - 2 * c[2].x + c[1].x)), 6 * (s * (c[2].y - 2 * c[1].y + c[0].y) + t * (c[3].y - 2 * c[2].y + c[1].y)) };
        double k = dot(v, v) + dot(d, w);
        if (fabs(k) > 1e-12) u[i] = fmin(1, fmax(0, t - dot(d, v) / k));
    }
}

static bool flat(const V2 *p, int n, double tol)
{
    V2 a = less(p[n - 1], p[0]);
    double l = hypot(a.x, a.y);
    if (l < 1e-9) return false;
    for (int i = 1; i + 1 < n; i++) {
        V2 d = less(p[i], p[0]);
        double along = dot(a, d) / l;
        if (fabs(a.x * d.y - a.y * d.x) / l > tol || along < -tol || along > l + tol) return false;
    }
    return true;
}

static V2 way_at(const V2 *p, int n, int i, int by) { return unit(less(p[imin(n - 1, i + by)], p[imax(0, i - by)])); }

static void fit(const V2 *p, int n, V2 a, V2 b, double tol, int deep, Path *out)
{
    V2 c[4];
    int at;
    if (n < 2) return;
    if (n == 2 || (!deep && flat(p, n, tol * .75))) { path_line(out, (float)p[n - 1].x, (float)p[n - 1].y); return; }
    double *u = mem_alloc((size_t)n * sizeof *u), e;
    for (int i = 1; i < n; i++) u[i] = u[i - 1] + hypot(p[i].x - p[i - 1].x, p[i].y - p[i - 1].y);
    for (int i = 1; i < n; i++) u[i] /= fmax(1e-12, u[n - 1]);
    u[n - 1] = 1;
    handles(p, u, n, a, b, c);
    e = worst(p, u, n, c, &at);
    for (int k = 0; k < 8 && e > tol && e < tol * 16; k++) {
        better(p, u, n, c);
        handles(p, u, n, a, b, c);
        e = worst(p, u, n, c, &at);
    }
    mem_free(u);
    if (e <= tol || deep > 40) {
        path_cubic(out, (float)c[1].x, (float)c[1].y, (float)c[2].x, (float)c[2].y, (float)c[3].x, (float)c[3].y);
        return;
    }
    at = iclamp(at, 1, n - 2);
    V2 way = way_at(p, n, at, 2), back = { -way.x, -way.y };
    fit(p, at + 1, a, back, tol, deep + 1, out);
    fit(p + at, n - at, way, b, tol, deep + 1, out);
}

/* ---- corners ---- */

typedef VEC(V2) Points;

/* The line that goes through those points, as a place and a way. */
static void through(const Points *p, int from, int many, int step, V2 *at, V2 *way)
{
    double sx = 0, sy = 0, xx = 0, xy = 0, yy = 0;
    for (int i = 0; i < many; i++) { V2 q = p->v[((from + i * step) % p->n + p->n) % p->n]; sx += q.x; sy += q.y; }
    sx /= many;
    sy /= many;
    for (int i = 0; i < many; i++) { V2 q = p->v[((from + i * step) % p->n + p->n) % p->n]; q.x -= sx; q.y -= sy; xx += q.x * q.x; xy += q.x * q.y; yy += q.y * q.y; }
    double t = .5 * atan2(2 * xy, xx - yy);
    *at = (V2){ sx, sy };
    *way = (V2){ cos(t), sin(t) };
}

/* Those where the line turns at once. What is seen of a corner is always a little round: it goes where its two sides meet. */
static void corners(Points *p, int by, u8 *is)
{
    int n = p->n;
    double *turn = mem_alloc((size_t)n * sizeof *turn);
    Points to = { 0 };
    for (int i = 0; i < n; i++) {
        V2 a = less(p->v[i], p->v[(i - by + n) % n]), b = less(p->v[(i + by) % n], p->v[i]);
        turn[i] = fabs(atan2(a.x * b.y - a.y * b.x, dot(a, b)));
        vec_push(&to, p->v[i]);
    }
    for (int i = 0; i < n; i++) {
        bool most = turn[i] > BEND;
        for (int k = 1; k <= by && most; k++) most = turn[i] >= turn[(i + k) % n] && turn[i] > turn[(i - k + n) % n];
        if (!most) continue;
        is[i] = 1;
        V2 a, b, u, v;
        int many = imax(3, by);
        through(p, i - 2, many, -1, &a, &u);
        through(p, i + 2, many, 1, &b, &v);
        double det = u.x * v.y - u.y * v.x;
        if (fabs(det) < .2) continue;
        double t = ((b.x - a.x) * v.y - (b.y - a.y) * v.x) / det;
        V2 q = { a.x + u.x * t, a.y + u.y * t };
        if (hypot(q.x - p->v[i].x, q.y - p->v[i].y) < LOOK * .75) to.v[i] = q;
    }
    memcpy(p->v, to.v, (size_t)n * sizeof *p->v);
    vec_free(&to);
    mem_free(turn);
}

/* At an even pace, that is how corners are looked for. */
static void even(const Pt *pt, int n, Points *to)
{
    double all = 0, next = 0, gone = 0;
    for (int i = 0; i < n; i++) all += hypot(pt[(i + 1) % n].x - pt[i].x, pt[(i + 1) % n].y - pt[i].y);
    int many = imax(6, (int)(all + .5));
    double step = all / many;
    to->n = 0;
    for (int i = 0; i < n; i++) {
        Pt a = pt[i], b = pt[(i + 1) % n];
        double l = hypot(b.x - a.x, b.y - a.y);
        for (; next < gone + l && to->n < many; next += step) { double t = l > 0 ? (next - gone) / l : 0; vec_push(to, ((V2){ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t })); }
        gone += l;
    }
}

void trace_loop(const Pt *pt, int n, float tol, Path *out)
{
    Points p = { 0 }, one = { 0 };
    if (n < 3) return;
    even(pt, n, &p);
    int by = iclamp((int)LOOK, 2, imax(2, p.n / 6)), first = -1;
    u8 *is = mem_alloc((size_t)p.n);
    if (p.n >= 12) corners(&p, by, is);
    for (int i = 0; i < p.n && first < 0; i++) if (is[i]) first = i;
    int from = first < 0 ? 0 : first;
    path_move(out, (float)p.v[from].x, (float)p.v[from].y);
    vec_push(&one, p.v[from]);
    V2 whole = unit(less(p.v[(from + 1) % p.n], p.v[(from + p.n - 1) % p.n]));      /* without corners it closes as smoothly as it goes on */
    for (int i = 1; i <= p.n; i++) {
        int k = (from + i) % p.n;
        vec_push(&one, p.v[k]);
        if (!is[k] && i < p.n) continue;
        V2 a = first < 0 ? whole : unit(less(one.v[imin(2, one.n - 1)], one.v[0])), b = first < 0 ? (V2){ -whole.x, -whole.y } : unit(less(one.v[imax(0, one.n - 3)], one.v[one.n - 1]));
        fit(one.v, one.n, a, b, tol, 0, out);
        one.n = 0;
        vec_push(&one, p.v[k]);
    }
    path_close(out);
    mem_free(is);
    vec_free(&p);
    vec_free(&one);
}

/* ---- edges ---- */

void trace_edges(const float *v, int w, int h, float level, float tol, Path *out)
{
    /* a place more on each side, empty. Each side of a cell that is crossed knows which one the edge goes to */
    int gw = w + 2, gh = h + 2, sides = gw * gh * 2;
    int *next = mem_alloc((size_t)sides * sizeof *next);
    #define AT(x, y) ((x) < 1 || (y) < 1 || (x) > w || (y) > h ? -level : v[((y) - 1) * w + (x) - 1] - level)
    for (int y = 0; y + 1 < gh; y++) for (int x = 0; x + 1 < gw; x++) {
        const float c[4] = { AT(x, y), AT(x + 1, y), AT(x + 1, y + 1), AT(x, y + 1) };
        int in = (c[0] > 0) + (c[1] > 0) + (c[2] > 0) + (c[3] > 0);
        if (!in || in == 4) continue;
        const int side[4] = { (y * gw + x) * 2, (y * gw + x + 1) * 2 + 1, ((y + 1) * gw + x) * 2, (y * gw + x) * 2 + 1 };
        bool joined = c[0] + c[1] + c[2] + c[3] > 0;
        for (int k = 0; k < 4; k++) {
            if (c[k] > 0 || c[(k + 1) & 3] <= 0) continue;         /* it goes in by this side */
            int o = k;
            /* and out by the next one; or, when two that face each other are together, by the one before */
            bool two = in == 2 && (c[k] > 0) == (c[(k + 2) & 3] > 0);
            do o = (o + (two && joined ? 3 : 1)) & 3; while (!(c[o] > 0 && c[(o + 1) & 3] <= 0));
            next[side[k]] = side[o] + 1;
        }
    }
    VEC(Pt) loop = { 0 };
    for (int s = 0; s < sides; s++) {
        loop.n = 0;
        for (int at = s; next[at];) {
            int x = at / 2 % gw, y = at / 2 / gw, to = next[at] - 1;
            float a = AT(x, y), b = at & 1 ? AT(x, y + 1) : AT(x + 1, y), t = a / (a - b);
            vec_push(&loop, ((Pt){ (float)x - .5f + (at & 1 ? 0 : t), (float)y - .5f + (at & 1 ? t : 0) }));
            next[at] = 0;
            at = to;
        }
        if (loop.n >= 3) trace_loop(loop.v, loop.n, tol, out);
    }
    #undef AT
    vec_free(&loop);
    mem_free(next);
}
