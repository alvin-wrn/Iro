/* What a drag of a handle does to a box, and that the edit leaves the box there. */
#include "canvas/handles.h"
#include "doc/transform.h"
#include "test.h"

static bool at(const int b[4], Stretch s, double x0, double y0, double x1, double y1)
{
    Affine a = affine_about((b[0] + b[2]) / 2., (b[1] + b[3]) / 2., 0, s.sx, s.sy);
    const double *m = a.m;
    double v[4] = { m[0] * b[0] + m[2] + s.dx, m[4] * b[1] + m[5] + s.dy, m[0] * b[2] + m[2] + s.dx, m[4] * b[3] + m[5] + s.dy }, w[4] = { x0, y0, x1, y1 };
    for (int i = 0; i < 4; i++) if (fabs(v[i] - w[i]) > 1e-6) return false;
    return true;
}

int main(void)
{
    const int b[4] = { 100, 200, 300, 300 };
    CHECK(at(b, handles_stretch(b, 1, 0, 400, 999, true, false), 100, 175, 400, 325));      /* a side keeps the shape too: the other one stays */
    CHECK(at(b, handles_stretch(b, 1, 0, 400, 999, false, false), 100, 200, 400, 300));     /* or not */
    CHECK(at(b, handles_stretch(b, 0, 1, 999, 400, false, true), 100, 100, 300, 400));
    CHECK(at(b, handles_stretch(b, -1, 0, 0, 999, true, false), 0, 175, 300, 325));
    CHECK(at(b, handles_stretch(b, 0, -1, 999, 100, true, false), 0, 100, 400, 300));
    CHECK(at(b, handles_stretch(b, 0, 1, 999, 400, true, true), -100, 100, 500, 400));       /* from the middle */
    CHECK(at(b, handles_stretch(b, 1, 1, 500, 400, true, false), 100, 200, 500, 400));      /* a corner keeps the shape */
    CHECK(at(b, handles_stretch(b, 1, 1, 500, 250, false, false), 100, 200, 500, 250));     /* or not */
    CHECK(at(b, handles_stretch(b, -1, -1, 0, 150, true, true), 0, 150, 400, 350));
    CHECK(at(b, handles_stretch(b, 1, 0, 0, 0, true, false), 100, 225, 0, 275));            /* past the other side: in a mirror */
    Stretch s = handles_stretch(b, 1, 0, 100, 0, true, false);                              /* and never nothing */
    CHECK(fabs(s.sx * 200) >= 1 - 1e-9 && fabs(s.sy * 100) >= 1 - 1e-9);
    s = handles_stretch(b, 1, 1, 100, 200, true, false);
    CHECK(s.sx > 0 && s.sx == s.sy);
    /* the other ways: a corner on its own, a side that slants, and both of them at once */
    double to[4][2], u = 0, v = 0;
    Affine a, back;
    handles_bend(b, 1, 1, 30, -10, false, false, to);
    CHECK(to[3][0] == 330 && to[3][1] == 290 && to[0][0] == 100 && to[1][0] == 300 && to[2][1] == 300);
    CHECK(affine_corners(b, to, &a) && affine_bends(a.m) && affine_invert(&a, &back));
    for (int i = 0; i < 4; i++) {
        CHECK(affine_at(a.m, b[i & 1 ? 2 : 0], b[i >> 1 ? 3 : 1], &u, &v) && fabs(u - to[i][0]) < 1e-6 && fabs(v - to[i][1]) < 1e-6);
        CHECK(affine_at(back.m, to[i][0], to[i][1], &u, &v) && fabs(u - b[i & 1 ? 2 : 0]) < 1e-6 && fabs(v - b[i >> 1 ? 3 : 1]) < 1e-6);
    }
    Affine twice = affine_after(&back, a.m);
    CHECK(affine_at(twice.m, 123, 234, &u, &v) && fabs(u - 123) < 1e-6 && fabs(v - 234) < 1e-6);
    /* and what is most like it at a place is that around there */
    Affine near_ = affine_near(a.m, 200, 250);
    double p = 0, q = 0;
    affine_at(a.m, 200.01, 250.01, &u, &v);
    affine_at(near_.m, 200.01, 250.01, &p, &q);
    CHECK(!affine_bends(near_.m) && fabs(u - p) < 1e-5 && fabs(v - q) < 1e-5);
    handles_bend(b, 0, -1, 40, 0, false, false, to);
    CHECK(affine_corners(b, to, &a) && !affine_bends(a.m) && fabs(a.m[1] + .4) < 1e-9 && a.m[4] == 1);
    handles_bend(b, 0, -1, 40, 7, true, true, to);
    CHECK(to[0][0] == 140 && to[1][0] == 340 && to[2][0] == 60 && to[0][1] == 200);
    handles_bend(b, -1, -1, 20, 5, true, false, to);
    CHECK(to[0][0] == 120 && to[0][1] == 205 && to[3][0] == 280 && to[3][1] == 295);
    handles_bend(b, -1, -1, 20, 5, true, true, to);
    CHECK(to[0][0] == 120 && to[0][1] == 200 && to[1][0] == 280 && to[1][1] == 200 && to[3][0] == 300);
    CHECK(affine_corners(b, to, &a) && affine_bends(a.m));
    handles_bend(b, 1, 1, -150, -80, false, false, to);                                     /* with a dent there is none */
    CHECK(!affine_corners(b, to, &a));
    return REPORT("handles");
}
