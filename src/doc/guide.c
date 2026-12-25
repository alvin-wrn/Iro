#include "doc/guide.h"

#define PI_ 3.14159265358979323846
#define FAR_AWAY 1e6
#define SHORT .01                       /* a line cannot be less than this */
#define MOST_POINTS 1000000             /* only so that sizes can be counted */

const char *const key_ids[KEYS] = { "", "start", "end", "middle", "center", "right", "top", "left", "bottom" };
const char *const curve_ids[CURVE_KINDS] = { "through", "smooth", "bezier" };

static double round_angle(double a, double whole)
{
    a = fmod(a, whole);
    return a < 0 ? a + whole : a;
}

char guide_axis(const Guide *g, double *at)
{
    if (g->shape != GUIDE_LINE || g->length || (g->angle != 0 && g->angle != 90)) return 0;
    *at = g->angle ? g->x : g->y;
    return g->angle ? 'x' : 'y';
}

Guide guide_line(double x, double y, double angle) { return (Guide){ .shape = GUIDE_LINE, .x = x, .y = y, .angle = angle }; }

Guide guide_between(double aspect, double x0, double y0, double x1, double y1)
{
    return (Guide){ .shape = GUIDE_LINE, .x = x0, .y = y0, .angle = guide_angle_to(x0, y0, aspect, x1, y1), .length = hypot((x1 - x0) * aspect, y1 - y0) };
}

bool guide_tidy(Guide *g)
{
    double all[] = { g->x, g->y, g->angle, g->radius, g->sweep, g->length };
    for (int i = 0; i < COUNT(all); i++) if (!isfinite(all[i])) return false;
    if ((int)g->shape < 0 || g->shape >= GUIDE_SHAPES) return false;
    if ((g->shape == GUIDE_CURVE) != (g->curve != NULL)) return false;
    if (g->curve) {
        g->x = g->curve->pt[0][0];
        g->y = g->curve->pt[0][1];
        g->angle = g->radius = g->sweep = g->length = 0;
    }
    if (fabs(g->x) > FAR_AWAY || fabs(g->y) > FAR_AWAY) return false;
    if (g->shape == GUIDE_LINE) {
        if (g->length < 0 || g->length > FAR_AWAY || (g->length && g->length < SHORT)) return false;
        g->angle = round_angle(g->angle, g->length ? 360 : 180);
        g->radius = g->sweep = 0;
    }
    if (g->shape == GUIDE_ARC) {
        g->length = 0;
        g->angle = round_angle(g->angle, 360);
        if (!(g->radius >= 1) || g->radius > FAR_AWAY) return false;
        g->sweep = fmin(360, fmax(1, g->sweep));
    }
    if (g->color) g->color |= 0xFF000000u;
    return true;
}

bool guide_same(const Guide *a, const Guide *b)
{
    if (a->shape != b->shape || a->layer != b->layer || a->color != b->color || a->hidden != b->hidden || a->locked != b->locked || strcmp(a->name, b->name)) return false;
    if (a->x != b->x || a->y != b->y || a->angle != b->angle || a->radius != b->radius || a->sweep != b->sweep || a->length != b->length) return false;
    return curve_same(a->curve, b->curve);
}

double guide_angle_to(double cx, double cy, double aspect, double x, double y)
{
    return round_angle(atan2(cy - y, (x - cx) * aspect) * 180 / PI_, 360);
}

bool guide_arc_through(double p[3][2], double aspect, bool whole, Guide *g)
{
    double ax = p[0][0] * aspect, ay = p[0][1], bx = p[1][0] * aspect - ax, by = p[1][1] - ay, cx = p[2][0] * aspect - ax, cy = p[2][1] - ay;
    double d = 2 * (bx * cy - by * cx), b2 = bx * bx + by * by, c2 = cx * cx + cy * cy;
    if (fabs(d) < 1e-6 * (b2 + c2)) return false;
    double ux = (cy * b2 - by * c2) / d, uy = (bx * c2 - cx * b2) / d;
    *g = (Guide){ .shape = GUIDE_ARC, .x = (ax + ux) / aspect, .y = ay + uy, .radius = hypot(ux, uy), .sweep = 360 };
    if (whole) return guide_tidy(g);
    double from = guide_angle_to(g->x, g->y, aspect, p[0][0], p[0][1]), by_ = round_angle(guide_angle_to(g->x, g->y, aspect, p[1][0], p[1][1]) - from, 360);
    double to = round_angle(guide_angle_to(g->x, g->y, aspect, p[2][0], p[2][1]) - from, 360);
    g->angle = by_ < to ? from : from + to;
    g->sweep = by_ < to ? to : 360 - to;
    return guide_tidy(g);
}

/* ---- curves ---- */

static void mix(const double a[2], const double b[2], double t, double o[2])
{
    double x = a[0] + (b[0] - a[0]) * t, y = a[1] + (b[1] - a[1]) * t;
    o[0] = x;
    o[1] = y;
}

void cubic_at(Cubic c, double t, double o[2])
{
    double u = 1 - t, w[4] = { u * u * u, 3 * u * u * t, 3 * u * t * t, t * t * t };
    o[0] = o[1] = 0;
    for (int i = 0; i < 4; i++) for (int k = 0; k < 2; k++) o[k] += w[i] * c[i][k];
}

#define P(i) c->pt[(i) % n]
/* The bends of both sides are the same at each point, and there is none at the ends. */
static void through(const Curve *c)
{
    int n = c->n;
    double *h = mem_alloc((size_t)n * 3 * sizeof *h), (*d)[2] = (double (*)[2])(h + n);
    for (int i = 0; i < c->pieces; i++) h[i] = fmax(1e-3, sqrt(hypot(P(i + 1)[0] - P(i)[0], P(i + 1)[1] - P(i)[1])));
    /* each round takes away three quarters of what is wrong */
    for (int turn = 0; turn < 40; turn++) for (int i = 0; i < n; i++) for (int k = 0; k < 2; k++) {
        double sum = 0, by = 0;
        if (i || c->closed) { int j = (i + n - 1) % n; double q = 1 / h[j]; sum += 3 * (P(i)[k] - P(j)[k]) * q * q - d[j][k] * q; by += 2 * q; }
        if (i < n - 1 || c->closed) { int j = (i + 1) % n; double q = 1 / h[i]; sum += 3 * (P(j)[k] - P(i)[k]) * q * q - d[j][k] * q; by += 2 * q; }
        d[i][k] = sum / by;
    }
    for (int i = 0; i < c->pieces; i++) for (int k = 0; k < 2; k++) {
        double (*o)[2] = c->cubic[i];
        o[0][k] = P(i)[k];
        o[1][k] = P(i)[k] + d[i][k] * h[i] / 3;
        o[2][k] = P(i + 1)[k] - d[(i + 1) % n][k] * h[i] / 3;
        o[3][k] = P(i + 1)[k];
    }
    mem_free(h);
}

/* A point of the polar form of a B-spline of that degree, in its piece `at`. Its knots are one
   apart, and those of the ends are repeated. */
static void polar(const Curve *c, int degree, int at, const double *u, double o[2])
{
    double q[4][2];
#define KNOT(i) (double)iclamp((i) - degree, 0, c->pieces)
    for (int i = 0; i <= degree; i++) memcpy(q[i], c->pt[at - degree + i], sizeof q[i]);
    for (int r = 1; r <= degree; r++) for (int i = degree; i >= r; i--) {
        double lo = KNOT(at - degree + i), hi = KNOT(at + 1 + i - r);
        mix(q[i - 1], q[i], (u[r - 1] - lo) / (hi - lo), q[i]);
    }
#undef KNOT
    memcpy(o, q[degree], sizeof q[degree]);
}

static void smooth(const Curve *c)
{
    int n = c->n, degree = imin(3, n - 1);
    for (int i = 0; i < c->pieces; i++) {
        double (*o)[2] = c->cubic[i], q[4][2];
        for (int k = 0; k < 2 && c->closed; k++) {
            double a = P(i + n - 1)[k], b = P(i)[k], e = P(i + 1)[k], d = P(i + 2)[k];
            o[0][k] = (a + 4 * b + e) / 6;
            o[1][k] = (2 * b + e) / 3;
            o[2][k] = (b + 2 * e) / 3;
            o[3][k] = (b + 4 * e + d) / 6;
        }
        if (c->closed) continue;
        for (int k = 0; k <= degree; k++) {
            double at[3];
            for (int r = 0; r < degree; r++) at[r] = r < degree - k ? i : i + 1;
            polar(c, degree, i + degree, at, q[k]);
        }
        double t = degree == 1 ? 1 / 3. : degree == 2 ? 2 / 3. : 1;
        memcpy(o[0], q[0], sizeof q[0]);
        memcpy(o[3], q[degree], sizeof q[0]);
        mix(q[0], q[1], t, o[1]);
        mix(q[degree], q[degree - 1], t, o[2]);
    }
}
#undef P

Curve *curve_new(CurveKind kind, bool closed, double (*pt)[2], int n)
{
    if ((int)kind < 0 || kind >= CURVE_KINDS || n > MOST_POINTS) return NULL;
    if (kind == CURVE_BEZIER) n = closed ? n / 3 * 3 : (n - 1) / 3 * 3 + 1;
    if (n < (closed ? 3 : kind == CURVE_BEZIER ? 4 : 2)) return NULL;
    for (int i = 0; i < n; i++) for (int k = 0; k < 2; k++) if (!(fabs(pt[i][k]) <= FAR_AWAY)) return NULL;
    Curve *c = mem_alloc(sizeof *c);
    c->refs = 1;
    c->kind = kind;
    c->closed = closed;
    c->n = n;
    c->pieces = kind == CURVE_BEZIER ? closed ? n / 3 : (n - 1) / 3 : closed ? n : kind == CURVE_THROUGH ? n - 1 : n - imin(3, n - 1);
    c->pt = mem_alloc((size_t)n * sizeof *c->pt);
    c->cubic = mem_alloc((size_t)c->pieces * sizeof *c->cubic);
    memcpy(c->pt, pt, (size_t)n * sizeof *c->pt);
    if (kind == CURVE_THROUGH) through(c);
    if (kind == CURVE_SMOOTH) smooth(c);
    if (kind == CURVE_BEZIER) for (int i = 0; i < c->pieces; i++) for (int k = 0; k < 4; k++) memcpy(c->cubic[i][k], pt[(i * 3 + k) % n], sizeof c->cubic[i][k]);
    return c;
}

Curve *curve_ref(Curve *c) { InterlockedIncrement(&c->refs); return c; }

void curve_free(Curve *c)
{
    if (!c || InterlockedDecrement(&c->refs)) return;
    mem_free(c->pt);
    mem_free(c->cubic);
    mem_free(c);
}

bool curve_same(const Curve *a, const Curve *b)
{
    return a == b || (a && b && a->kind == b->kind && a->closed == b->closed && a->n == b->n && !memcmp(a->pt, b->pt, (size_t)a->n * sizeof *a->pt));
}

bool guide_put_points(Guide *g, double (*pt)[2], int n)
{
    Curve *c = curve_new(g->curve->kind, g->curve->closed, pt, n);
    if (!c) return false;
    guide_leave(g);
    g->curve = c;
    return guide_tidy(g);
}

/* Its points, to be changed, with room for more. */
static double (*points_of(const Guide *g, int more))[2]
{
    double (*pt)[2] = mem_alloc((size_t)(g->curve->n + more) * sizeof *pt);
    memcpy(pt, g->curve->pt, (size_t)g->curve->n * sizeof *pt);
    return pt;
}

/* No nearer than this: the box of what pulls it. */
static double box_away(Cubic c, double aspect, double x, double y)
{
    double away[2];
    for (int k = 0; k < 2; k++) {
        double lo = fmin(fmin(c[0][k], c[1][k]), fmin(c[2][k], c[3][k])), hi = fmax(fmax(c[0][k], c[1][k]), fmax(c[2][k], c[3][k])), at = k ? y : x;
        away[k] = fmax(0, fmax(lo - at, at - hi)) * (k ? 1 : aspect);
    }
    return hypot(away[0], away[1]);
}

/* It goes more or less the same way all along. */
static bool simple(Cubic c)
{
    double dx = c[3][0] - c[0][0], dy = c[3][1] - c[0][1], far_ = hypot(dx, dy);
    for (int i = 0; i < 3; i++) {
        double x = c[i + 1][0] - c[i][0], y = c[i + 1][1] - c[i][1];
        if (x * dx + y * dy < .8 * far_ * hypot(x, y)) return false;
    }
    return true;
}

/* Lessens *best, the distance to the nearest place, when the part of it from t0 to t1, that is c, comes
   nearer. It is cut in two until each part is simple, and those that cannot be nearer are left out. */
static bool nearest(Cubic c, double t0, double t1, double aspect, double x, double y, double *best, double *t)
{
    double o[2];
    if (box_away(c, aspect, x, y) >= *best) return false;
    if (t1 - t0 < 1e-4 || simple(c)) {
        double at = .5, now = 1e300;
        for (int i = 0; i <= 4; i++) {
            cubic_at(c, i / 4., o);
            double e = hypot((o[0] - x) * aspect, o[1] - y);
            if (e < now) { now = e; at = i / 4.; }
        }
        for (double step = .25; step > 1e-10; step *= .5) for (int s = -1; s <= 1; s += 2) {
            double q = fmin(1, fmax(0, at + s * step));
            cubic_at(c, q, o);
            double e = hypot((o[0] - x) * aspect, o[1] - y);
            if (e < now) { now = e; at = q; }
        }
        if (now >= *best) return false;
        *best = now;
        *t = t0 + (t1 - t0) * at;
        return true;
    }
    Cubic a, b;
    double m[2], mid = (t0 + t1) / 2;
    memcpy(a[0], c[0], sizeof m);
    memcpy(b[3], c[3], sizeof m);
    mix(c[0], c[1], .5, a[1]);
    mix(c[1], c[2], .5, m);
    mix(c[2], c[3], .5, b[2]);
    mix(a[1], m, .5, a[2]);
    mix(m, b[2], .5, b[1]);
    mix(a[2], b[1], .5, a[3]);
    memcpy(b[0], a[3], sizeof m);
    bool one = nearest(a, t0, mid, aspect, x, y, best, t), other = nearest(b, mid, t1, aspect, x, y, best, t);
    return one || other;
}

static double on_curve(const Curve *v, double aspect, double x, double y, int *piece, double *t, double o[2])
{
    double best = 1e300;
    *piece = 0;
    *t = 0;
    for (int i = 0; i < v->pieces; i++) if (nearest(v->cubic[i], 0, 1, aspect, x, y, &best, t)) *piece = i;
    cubic_at(v->cubic[*piece], *t, o);
    return hypot((o[0] - x) * aspect, o[1] - y);
}
int guide_add_point(Guide *g, double aspect, double x, double y)
{
    if (g->shape != GUIDE_CURVE) return -1;
    const Curve *v = g->curve;
    int piece, n = v->n, at;
    double t, o[2], (*pt)[2] = points_of(g, 3);
    on_curve(v, aspect, x, y, &piece, &t, o);
    if (v->kind != CURVE_BEZIER) {
        at = piece + 1;
        if (v->kind == CURVE_SMOOTH) {                  /* between the two that are nearest to it */
            double best = 1e300;
            for (int i = 0; i < (v->closed ? n : n - 1); i++) {
                const double *a = pt[i], *b = pt[(i + 1) % n];
                double d = hypot(a[0] - o[0], a[1] - o[1]) + hypot(b[0] - o[0], b[1] - o[1]) - hypot(a[0] - b[0], a[1] - b[1]);
                if (d < best) { best = d; at = i + 1; }
            }
        }
        memmove(pt + at + 1, pt + at, (size_t)(n - at) * sizeof *pt);
        memcpy(pt[at], o, sizeof o);
        n++;
    } else {
        double (*c)[2] = v->cubic[piece], a[2], b[2], m[2], d[2], e[2];
        mix(c[0], c[1], t, a);
        mix(c[1], c[2], t, m);
        mix(c[2], c[3], t, b);
        mix(a, m, t, d);
        mix(m, b, t, e);
        const double *now[5] = { a, d, o, e, b };
        at = piece * 3 + 1;
        memmove(pt + at + 4, pt + at + 1, (size_t)(n - at - 1) * sizeof *pt);
        for (int i = 0; i < 5; i++) memcpy(pt[at + i], now[i], sizeof *pt);
        n += 3;
        at += 2;
    }
    if (!guide_put_points(g, pt, n)) at = -1;
    mem_free(pt);
    return at;
}

bool guide_drop_point(Guide *g, int i)
{
    if (g->shape != GUIDE_CURVE || i < 0 || i >= g->curve->n) return false;
    int n = g->curve->n, less = g->curve->kind == CURVE_BEZIER ? 3 : 1, at = i;
    if (less == 3 && i % 3) return false;               /* what pulls does not go by itself */
    if (less == 3) at = !i ? 0 : i == n - 1 ? i - 2 : i - 1;
    double (*pt)[2] = points_of(g, 0);
    memmove(pt + at, pt + at + less, (size_t)(n - at - less) * sizeof *pt);
    bool done = guide_put_points(g, pt, n - less);
    mem_free(pt);
    return done;
}

void guide_drag_point(Guide *g, int i, double x, double y, bool alone)
{
    int n = g->curve->n;
    bool closed = g->curve->closed;
    double (*pt)[2] = points_of(g, 0), dx = x - pt[i][0], dy = y - pt[i][1];
    pt[i][0] = x;
    pt[i][1] = y;
    if (g->curve->kind == CURVE_BEZIER && i % 3 == 0) {
        for (int s = -1; s <= 1; s += 2) {
            int k = closed ? (i + s + n) % n : i + s;
            if (k < 0 || k >= n) continue;
            pt[k][0] += dx;
            pt[k][1] += dy;
        }
    } else if (g->curve->kind == CURVE_BEZIER && !alone) {
        int from = i % 3 == 1 ? i - 1 : i + 1, to = i % 3 == 1 ? i - 2 : i + 2;
        if (closed) { from %= n; to = (to + n) % n; }
        if (to >= 0 && to < n) for (int k = 0; k < 2; k++) pt[to][k] = 2 * pt[from][k] - pt[i][k];
    }
    guide_put_points(g, pt, n);
    mem_free(pt);
}

/* ---- any of them ---- */

void guide_point(const Guide *g, double aspect, double v, double *px, double *py)
{
    if (g->shape == GUIDE_CURVE) {
        double o[2];
        int i = iclamp((int)v, 0, g->curve->pieces - 1);
        cubic_at(g->curve->cubic[i], v - i, o);
        *px = o[0];
        *py = o[1];
        return;
    }
    bool arc = g->shape == GUIDE_ARC;
    double a = arc ? v : g->angle, r = arc ? g->radius : v, co = a == 90 ? 0 : cos(a * PI_ / 180);
    *px = g->x + co * r / aspect;
    *py = g->y - sin(a * PI_ / 180) * r;
}

double guide_closest(const Guide *g, double aspect, double x, double y, double *px, double *py)
{
    double at, u = (x - g->x) * aspect, v = g->y - y;
    char axis = guide_axis(g, &at);
    *px = x;
    *py = y;
    if (axis == 'x') { *px = at; return fabs(x - at) * aspect; }
    if (axis == 'y') { *py = at; return fabs(y - at); }
    if (g->shape == GUIDE_CURVE) {
        int piece;
        double t, o[2], d = on_curve(g->curve, aspect, x, y, &piece, &t, o);
        *px = o[0];
        *py = o[1];
        return d;
    }
    if (g->shape == GUIDE_LINE) {
        double a = g->angle * PI_ / 180, to = u * cos(a) + v * sin(a);
        guide_point(g, aspect, g->length ? fmin(g->length, fmax(0, to)) : to, px, py);
    } else {
        double a = u || v ? guide_angle_to(g->x, g->y, aspect, x, y) : g->angle, in = round_angle(a - g->angle, 360);
        if (in > g->sweep) a = in - g->sweep < 360 - in ? g->angle + g->sweep : g->angle;      /* past an end: that end */
        guide_point(g, aspect, a, px, py);
    }
    return hypot((x - *px) * aspect, y - *py);
}

/* From one to the other and back, each time to the nearest place, until both are the same. */
bool guide_cross(const Guide *a, const Guide *b, double aspect, double x, double y, double *px, double *py)
{
    for (int i = 0; i < 400; i++) {
        double d = guide_closest(b, aspect, x, y, &x, &y);
        d = fmax(d, guide_closest(a, aspect, x, y, &x, &y));
        if (d < 1e-4) { *px = x; *py = y; return true; }
    }
    return false;
}

static void go(const double m[6], double *x, double *y)
{
    double a = *x, b = *y;
    *x = m[0] * a + m[1] * b + m[2];
    *y = m[3] * a + m[4] * b + m[5];
}

void guide_move(Guide *g, const double m[6], double aspect)
{
    if (g->shape == GUIDE_CURVE) {
        double (*pt)[2] = points_of(g, 0);
        for (int i = 0; i < g->curve->n; i++) go(m, &pt[i][0], &pt[i][1]);
        guide_put_points(g, pt, g->curve->n);
        mem_free(pt);
        return;
    }
    bool only_moved = m[0] == 1 && !m[1] && !m[3] && m[4] == 1;
    if (g->length && !only_moved) {
        double x0 = g->x, y0 = g->y, x1, y1;
        guide_point(g, aspect, g->length, &x1, &y1);
        go(m, &x0, &y0);
        go(m, &x1, &y1);
        Guide n = guide_between(aspect, x0, y0, x1, y1);
        g->x = x0;
        g->y = y0;
        g->angle = floor(n.angle * 1e9 + .5) / 1e9;
        g->length = floor(fmax(SHORT, n.length) * 1e9 + .5) / 1e9;
        guide_tidy(g);
        return;
    }
    if (!only_moved) {
        /* turned over, an arc begins where it ended */
        double turn = m[0] * m[4] - m[1] * m[3], a = (g->angle + (g->shape == GUIDE_ARC && turn < 0 ? g->sweep : 0)) * PI_ / 180, u = cos(a) / aspect, v = -sin(a);
        g->angle = floor(guide_angle_to(0, 0, aspect, m[0] * u + m[1] * v, m[3] * u + m[4] * v) * 1e9 + .5) / 1e9;
        g->radius *= sqrt(fabs(turn));
    }
    go(m, &g->x, &g->y);
    guide_tidy(g);
}

/* ---- the places that matter ---- */

bool guide_key(const Guide *g, double aspect, int key, double *x, double *y)
{
    if (g->shape == GUIDE_CURVE) {
        const Curve *v = g->curve;
        int i = key - KEY_POINT;
        if (key == KEY_START || key == KEY_END) { if (v->closed) return false; i = key == KEY_END ? v->n - 1 : 0; }
        if (i < 0 || i >= v->n) return false;
        *x = v->pt[i][0];
        *y = v->pt[i][1];
        return true;
    }
    if (g->shape == GUIDE_LINE) {
        if (!g->length || key < KEY_START || key > KEY_MIDDLE) return false;
        guide_point(g, aspect, key == KEY_START ? 0 : key == KEY_END ? g->length : g->length / 2, x, y);
        return true;
    }
    if (key < KEY_START || key > KEY_BOTTOM) return false;
    if (key == KEY_CENTER) { *x = g->x; *y = g->y; return true; }
    double a = key >= KEY_RIGHT ? (key - KEY_RIGHT) * 90 : g->angle + (key == KEY_START ? 0 : key == KEY_END ? g->sweep : g->sweep / 2);
    if (key < KEY_RIGHT ? g->sweep >= 360 : round_angle(a - g->angle, 360) > g->sweep) return false;
    if (key < KEY_RIGHT) { guide_point(g, aspect, a, x, y); return true; }
    *x = g->x + (key == KEY_RIGHT ? g->radius : key == KEY_LEFT ? -g->radius : 0) / aspect;
    *y = g->y + (key == KEY_BOTTOM ? g->radius : key == KEY_TOP ? -g->radius : 0);
    return true;
}

int guide_next_key(const Guide *g, int key)
{
    double x, y;
    if (g->shape == GUIDE_CURVE) {
        /* those that it goes through */
        const Curve *v = g->curve;
        int i = key < KEY_POINT ? 0 : key - KEY_POINT + 1;
        for (; i < v->n; i++) if (v->kind == CURVE_THROUGH || (v->kind == CURVE_BEZIER ? i % 3 == 0 : !v->closed && (!i || i == v->n - 1))) return KEY_POINT + i;
        return KEY_NONE;
    }
    while (++key <= KEY_BOTTOM) if (guide_key(g, 1, key, &x, &y)) return key;
    return KEY_NONE;
}

void guide_drag_key(Guide *g, double aspect, int key, double x, double y)
{
    double ox, oy, sx, sy, ex, ey;
    if (!guide_key(g, aspect, key, &ox, &oy)) return;
    if (g->shape == GUIDE_CURVE) { guide_drag_point(g, key == KEY_START ? 0 : key == KEY_END ? g->curve->n - 1 : key - KEY_POINT, x, y, false); return; }
    if (g->shape == GUIDE_LINE && key != KEY_MIDDLE) {
        guide_key(g, aspect, KEY_START, &sx, &sy);
        guide_key(g, aspect, KEY_END, &ex, &ey);
        Guide n = key == KEY_START ? guide_between(aspect, x, y, ex, ey) : guide_between(aspect, sx, sy, x, y);
        if (n.length < SHORT) return;
        g->x = n.x;
        g->y = n.y;
        g->angle = n.angle;
        g->length = n.length;
    } else { g->x += x - ox; g->y += y - oy; }
    guide_tidy(g);
}
