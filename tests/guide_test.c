/* Guides that are not straight: their geometry, what canvases do to them, and the magnet. */
#include "canvas/assist.h"
#include "canvas/snap.h"
#include "doc/edit.h"
#include "test.h"

static double rnd(double lo, double hi) { static u32 s = 5; s = s * 1664525 + 1013904223; return lo + (hi - lo) * (s >> 8) / 16777216.; }
static bool near_(double a, double b, double e) { return fabs(a - b) <= e; }

static Guide any(int shape)
{
    Guide g = { .shape = (GuideShape)shape, .x = rnd(0, 900), .y = rnd(0, 600), .angle = rnd(-400, 400), .radius = rnd(5, 700), .sweep = rnd(5, 360) };
    if (shape == GUIDE_CURVE) {
        CurveKind kind = (CurveKind)rnd(0, 3);
        bool closed = rnd(0, 1) > .5;
        int n = kind == CURVE_BEZIER ? closed ? 9 : 10 : (int)rnd(3, 12);
        double pt[12][2];
        for (int i = 0; i < n; i++) { pt[i][0] = rnd(0, 900); pt[i][1] = rnd(0, 600); }
        g.curve = curve_new(kind, closed, pt, n);
    } else if (rnd(0, 1) > .7) g.angle = rnd(0, 1) > .5 ? 90 : 0;
    CHECK(guide_tidy(&g));
    return g;
}

static int pieces(const Guide *g) { return g->curve->pieces; }

static void closest(void)
{
    /* never farther than any other point of it */
    bool on = true, least = true;
    for (int i = 0; i < 400; i++) {
        Guide g = any(i % 3);
        double aspect = i % 3 ? 1 : 1.46, x = rnd(-200, 1100), y = rnd(-200, 800), px, py, qx, qy;
        double d = guide_closest(&g, aspect, x, y, &px, &py);
        on &= guide_closest(&g, aspect, px, py, &qx, &qy) < 1e-6;
        for (int k = 0; k <= 200; k++) {
            guide_point(&g, aspect, g.shape == GUIDE_ARC ? g.angle + g.sweep * k / 200 : g.shape == GUIDE_CURVE ? pieces(&g) * k / 200. : (k - 100) * 20, &qx, &qy);
            least &= hypot((qx - x) * aspect, qy - y) >= d - 1e-6;
        }
        guide_leave(&g);
    }
    CHECK(on && least);
    Guide a = { .shape = GUIDE_LINE, .x = 0, .y = 100, .angle = 45 };
    double x, y;
    guide_closest(&a, 1, 100, 100, &x, &y);
    CHECK(near_(x, 50, 1e-9) && near_(y, 50, 1e-9));        /* it goes up to the right */
    Guide b = { .shape = GUIDE_ARC, .x = 100, .y = 100, .radius = 50, .sweep = 360 };
    CHECK(near_(guide_closest(&b, 1, 100, 20, &x, &y), 30, 1e-9) && near_(y, 50, 1e-9));
    Guide c = { .shape = GUIDE_ARC, .x = 0, .y = 0, .radius = 10, .angle = 0, .sweep = 90 };
    guide_closest(&c, 1, -10, -1, &x, &y);
    CHECK(near_(x, 0, 1e-9) && near_(y, -10, 1e-9));        /* past the end: the end */
    b = (Guide){ .shape = GUIDE_ARC, .x = 60, .y = 60, .radius = 50, .sweep = 360 };
    CHECK(guide_cross(&a, &b, 1, 60, 45, &x, &y) && near_(hypot(x - 60, y - 60), 50, 1e-3) && near_(x + y, 100, 1e-3));
    Guide bad_[] = { { .shape = GUIDE_ARC, .radius = 0, .sweep = 10 }, { .shape = GUIDE_LINE, .angle = NAN }, { .shape = GUIDE_LINE, .x = 1e30 }, { .shape = 9 }, { .shape = GUIDE_CURVE }, { .shape = GUIDE_CURVE, .curve = curve_new(CURVE_BEZIER, false, (double[3][2]){ { 0 } }, 3) } };
    for (int i = 0; i < 6; i++) CHECK(!guide_tidy(&bad_[i]));
}

/* Each point of the guide has to be on it after the turn too. */
static void turns(void)
{
    static const double m[][6] = { { 0, -1, 600, 1, 0, 0 }, { 0, 1, 0, -1, 0, 900 }, { -1, 0, 900, 0, -1, 600 }, { -1, 0, 900, 0, 1, 0 }, { 1, 0, 0, 0, -1, 600 } };
    for (int t = 0; t < 5; t++) {
        bool ok = true;
        for (int i = 0; i < 60; i++) {
            Guide g = any(i % 3), was = g;
            guide_hold(&was);
            guide_move(&g, m[t], 1);
            for (int k = 0; k <= 20; k++) {
                double x, y, px, py;
                guide_point(&was, 1, was.shape == GUIDE_ARC ? was.angle + was.sweep * k / 20 : was.shape == GUIDE_CURVE ? pieces(&was) * k / 20. : k * 40 - 400, &x, &y);
                ok &= guide_closest(&g, 1, m[t][0] * x + m[t][1] * y + m[t][2], m[t][3] * x + m[t][4] * y + m[t][5], &px, &py) < 1e-6;
            }
            double at;
            ok &= !guide_axis(&was, &at) == !guide_axis(&g, &at);
            guide_leave(&g);
            guide_leave(&was);
        }
        CHECK(ok);
    }
}

/* Curves: through their points, smooth from piece to piece, and the same with one more point. */
static void curves(void)
{
    bool on = true, joined = true, bends = true, same = true, less = true;
    for (int i = 0; i < 300; i++) {
        Guide g = any(GUIDE_CURVE);
        const Curve *v = g.curve;
        double x, y;
        int n = v->pieces;
        for (int k = 0; k < v->n; k++) if (v->kind == CURVE_THROUGH || (v->kind == CURVE_BEZIER && k % 3 == 0) || (v->kind == CURVE_SMOOTH && !v->closed && (!k || k == v->n - 1)))
            on &= guide_closest(&g, 1, v->pt[k][0], v->pt[k][1], &x, &y) < 1e-6;
        for (int k = 0; k + 1 < n + v->closed; k++) for (int q = 0; q < 2; q++) {
            double (*a)[2] = v->cubic[k], (*b)[2] = v->cubic[(k + 1) % n];
            joined &= near_(a[3][q], b[0][q], 1e-9);
            /* the same direction at both sides */
            if (v->kind != CURVE_BEZIER) bends &= fabs((a[3][0] - a[2][0]) * (b[1][1] - b[0][1]) - (a[3][1] - a[2][1]) * (b[1][0] - b[0][0])) < 1e-4 * (1 + hypot(a[3][0] - a[2][0], a[3][1] - a[2][1]) * hypot(b[1][0] - b[0][0], b[1][1] - b[0][1]));
        }
        Guide more = g;
        guide_hold(&more);
        int at = guide_add_point(&more, 1, rnd(0, 900), rnd(0, 600));
        same &= at > 0 && guide_tidy(&more) && more.curve->n > v->n;
        if (v->kind == CURVE_BEZIER) for (int k = 0; k <= 40; k++) {
            double px, py;
            guide_point(&g, 1, n * k / 40., &x, &y);
            same &= guide_closest(&more, 1, x, y, &px, &py) < 1e-6;
        }
        less &= guide_drop_point(&more, at) && more.curve->n == v->n;
        guide_leave(&more);
        guide_leave(&g);
    }
    CHECK(on);
    CHECK(joined);
    CHECK(bends);
    CHECK(same);
    CHECK(less);
    Guide a;
    CHECK(guide_arc_through((double[3][2]){ { 0, 100 }, { 100, 0 }, { 200, 100 } }, 1, false, &a) && near_(a.x, 100, 1e-9) && near_(a.y, 100, 1e-9) && near_(a.radius, 100, 1e-9) && near_(a.sweep, 180, 1e-9) && near_(a.angle, 0, 1e-9));
    CHECK(guide_arc_through((double[3][2]){ { 0, 100 }, { 100, 200 }, { 200, 100 } }, 1, false, &a) && near_(a.angle, 180, 1e-9) && near_(a.sweep, 180, 1e-9));
    CHECK(!guide_arc_through((double[3][2]){ { 0, 0 }, { 1, 1 }, { 2, 2 } }, 1, true, &a));
}

static void magnet(void)
{
    Canvas *c = canvas_make("c", 1000, 600, 0, "l");
    assist = (Assist){ .guides = true, .snap = true, .to_guides = true, .force = 100 };
    vec_push(&c->guide, ((Guide){ .shape = GUIDE_ARC, .x = 300, .y = 300, .radius = 100, .sweep = 360, .id = 1 }));
    vec_push(&c->guide, ((Guide){ .shape = GUIDE_LINE, .x = 300, .y = 300, .angle = 30, .id = 2 }));
    bool ok = true;
    for (int i = 0; i < 360; i += 7) {                      /* all around, inside and outside */
        float a = (float)i * IRO_PI / 180, r = i & 1 ? 104.f : 95.f, x = 300 + cosf(a) * r, y = 300 + sinf(a) * r;
        snap_point(c, 10, &x, &y);
        double off = fabs(hypot(x - 300, y - 300) - 100);
        ok &= off < .01 && (snap_hold().free_[0] || snap_hold().point);
    }
    CHECK(ok);
    float x = 300 + 100 * .866f + 3, y = 300 - 50 - 2;      /* where both cross */
    snap_point(c, 10, &x, &y);
    CHECK(near_(x, 386.6025, .01) && near_(y, 250, .01) && snap_hold().free_[0] && snap_hold().free_[1]);
    x = 500; y = 500;
    snap_point(c, 10, &x, &y);
    CHECK(x == 500 && y == 500 && !snap_hold().free_[0]);
    snap_ignore(0);
    x = 300; y = 404;
    snap_point(c, 10, &x, &y);
    CHECK(x == 300 && y == 404);
    snap_ignore(-1);
    /* a corner of what is moved */
    int box[4] = { 0, 0, 40, 40 };
    double dx = 300, dy = 403;
    snap_box(c, 10, box, &dx, &dy);
    CHECK(near_(dx, 300, .2) && near_(dy, 400, .01));
    vec_push(&c->guide, guide_line(0, 250, 0));            /* a straight one with a curve */
    x = 390; y = 252;
    snap_point(c, 10, &x, &y);
    CHECK(near_(y, 250, .01) && near_(x, 386.6025, .01) && snap_hold().free_[0]);
    assist.to_guides = false;
    x = 300; y = 404;
    snap_point(c, 10, &x, &y);
    CHECK(y == 404);
    canvas_free(c);
}

int main(void)
{
    closest();
    turns();
    curves();
    magnet();
    return REPORT("guide");
}
