#include "doc/guide.h"

#define PI_ 3.14159265358979323846
#define FAR_AWAY 1e6

static double round_angle(double a, double whole)
{
    a = fmod(a, whole);
    return a < 0 ? a + whole : a;
}

bool guide_tidy(Guide *g)
{
    double all[] = { g->at, g->x, g->y, g->angle, g->radius, g->sweep };
    for (int i = 0; i < COUNT(all); i++) if (!isfinite(all[i])) return false;
    if ((int)g->shape < 0 || g->shape >= GUIDE_SHAPES || fabs(g->x) > FAR_AWAY || fabs(g->y) > FAR_AWAY) return false;
    if (g->shape == GUIDE_ANGLED) { g->angle = round_angle(g->angle, 180); g->radius = g->sweep = 0; }
    if (g->shape == GUIDE_ARC) {
        g->angle = round_angle(g->angle, 360);
        if (!(g->radius >= 1) || g->radius > FAR_AWAY) return false;
        g->sweep = fmin(360, fmax(1, g->sweep));
    }
    return true;
}

bool guide_same(const Guide *a, const Guide *b)
{
    if (a->shape != b->shape || a->layer != b->layer) return false;
    if (a->shape == GUIDE_STRAIGHT) return a->vertical == b->vertical && a->at == b->at;
    return a->x == b->x && a->y == b->y && a->angle == b->angle && a->radius == b->radius && a->sweep == b->sweep;
}

double guide_angle_to(double cx, double cy, double aspect, double x, double y)
{
    return round_angle(atan2(cy - y, (x - cx) * aspect) * 180 / PI_, 360);
}

void guide_point(const Guide *g, double aspect, double v, double *px, double *py)
{
    bool arc = g->shape == GUIDE_ARC;
    double a = (arc ? v : g->angle) * PI_ / 180, r = arc ? g->radius : v;
    *px = g->x + cos(a) * r / aspect;
    *py = g->y - sin(a) * r;
}

double guide_closest(const Guide *g, double aspect, double x, double y, double *px, double *py)
{
    *px = x;
    *py = y;
    if (g->shape == GUIDE_STRAIGHT) {
        if (g->vertical) *px = g->at; else *py = g->at;
        return g->vertical ? fabs(x - g->at) * aspect : fabs(y - g->at);
    }
    double u = (x - g->x) * aspect, v = g->y - y;
    if (g->shape == GUIDE_ANGLED) {
        double a = g->angle * PI_ / 180;
        guide_point(g, aspect, u * cos(a) + v * sin(a), px, py);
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

void guide_turn(Guide *g, const double m[6], double aspect)
{
    if (g->shape == GUIDE_STRAIGHT) {
        double x = g->vertical ? g->at : 0, y = g->vertical ? 0 : g->at;
        g->vertical ^= fabs(m[1]) > fabs(m[0]);
        g->at = g->vertical ? m[0] * x + m[1] * y + m[2] : m[3] * x + m[4] * y + m[5];
        return;
    }
    /* turned over, an arc begins where it ended */
    double a = (g->angle + (g->shape == GUIDE_ARC && m[0] * m[4] - m[1] * m[3] < 0 ? g->sweep : 0)) * PI_ / 180;
    double u = cos(a) / aspect, v = -sin(a), x = g->x, y = g->y;
    g->angle = guide_angle_to(0, 0, aspect, m[0] * u + m[1] * v, m[3] * u + m[4] * v);
    g->x = m[0] * x + m[1] * y + m[2];
    g->y = m[3] * x + m[4] * y + m[5];
    guide_tidy(g);
}

void guide_move(Guide *g, const double m[6], double aspect)
{
    bool along = fabs(m[1]) < 1e-9 && fabs(m[3]) < 1e-9, across = fabs(m[0]) < 1e-9 && fabs(m[4]) < 1e-9;
    if (g->shape == GUIDE_STRAIGHT) {
        if (along || across) { guide_turn(g, m, aspect); return; }
        g->shape = GUIDE_ANGLED;
        g->x = g->vertical ? g->at : 0;
        g->y = g->vertical ? 0 : g->at;
        g->angle = g->vertical ? 90 : 0;
    }
    g->radius *= sqrt(fabs(m[0] * m[4] - m[1] * m[3]));
    guide_turn(g, m, aspect);
}
