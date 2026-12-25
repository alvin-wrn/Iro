#include "canvas/assist.h"
#include "canvas/rulers.h"
#include "canvas/snap.h"
#include "doc/refs.h"
#include "test.h"

int main(void)
{
    /* the pull: never jumps, never goes backwards, and sticks as much as asked */
    for (int f = 0; f <= 100; f += 10) {
        double last = -20, force = f / 100.;
        bool ok = true;
        for (double d = -20; d <= 20; d += .01) {
            double v = snap_pull(d, 10, force);
            ok &= v >= last - 1e-9 && fabs(v) <= fabs(d) + 1e-9 && (force > .95 || v - last <= .01 / (1 - force) + 1e-6);
            if (fabs(d) < 10 * force - 1e-6) ok &= v == 0;
            if (fabs(d) >= 10) ok &= v == d;
            last = v;
        }
        CHECK(ok);
    }
    CHECK(snap_pull(9.9, 10, 1) == 0 && fabs(snap_pull(3, 10, 0) - 3) < 1e-9);

    Canvas *c = canvas_make("c", 1000, 600, 0, "l");
    Guide g[] = { guide_line(200, 0, 90), guide_line(0, 90, 0), guide_line(208, 0, 90) };
    for (int i = 0; i < 3; i++) { g[i].id = 10 + (u32)i; vec_push(&c->guide, g[i]); }
    assist = (Assist){ .guides = true, .snap = true, .to_guides = true, .to_edges = true, .to_middle = true, .force = 100 };
    double v = 205, line = 0;
    float hx = 995, hy = 595;
    snap_point(c, 10, &hx, &hy);                                        /* references that are hidden do not pull */
    CHECK(hx == 995 && hy == 595 && snap_hold().end.kind == END_KINDS);
    c->marks = REFS_ALL;
    snap_point(c, 10, &hx, &hy);                                        /* a corner of the canvas */
    CHECK(hx == 1000 && hy == 600 && snap_hold().point && snap_hold().end.kind == END_CANVAS && snap_hold().end.part == 8);
    hx = 253; hy = 154;
    snap_point(c, 10, &hx, &hy);                                        /* its diagonal */
    CHECK(fabsf(hx * .6f - hy) < .01f && snap_hold().free_[0] == -1 && snap_hold().end.part == SPOT_DOWN);
    assist.to_edges = false;
    hx = 995; hy = 95;
    snap_point(c, 10, &hx, &hy);
    CHECK(hx == 995);
    assist.to_edges = true;
    CHECK(snap_value(c, true, 10, -1, &v, &line) && v == 208);          /* the nearest */
    v = 205;
    CHECK(snap_value(c, true, 10, 2, &v, &line) && v == 200);           /* but not itself */
    v = 89;
    CHECK(!snap_value(c, true, 10, -1, &v, &line) && v == 89);          /* a horizontal one does not pull in x */
    v = 503;
    CHECK(snap_value(c, true, 10, -1, &v, &line) && v == 500);
    assist.to_middle = false;
    v = 503;
    CHECK(!snap_value(c, true, 10, -1, &v, &line));
    float x = 995, y = 95;
    snap_point(c, 10, &x, &y);
    CHECK(x == 1000 && y == 90 && snap_hold().on[0] && snap_hold().on[1]);
    snap_release();
    CHECK(!snap_hold().on[0]);
    /* a box goes by the side that is nearest */
    int box[4] = { 0, 0, 100, 50 };
    double dx = 103, dy = 37;
    snap_box(c, 10, box, &dx, &dy);
    CHECK(dx == 100 && dy == 40);
    dx = -4; dy = 300;
    snap_box(c, 10, box, &dx, &dy);
    CHECK(dx == 0 && dy == 300);
    /* the places of a line with ends: its ends and its middle, and only when guides pull */
    Guide l = guide_between(1, 700, 400, 800, 500);
    l.id = 77;
    vec_push(&c->guide, l);
    static const double keys[3][2] = { { 700, 400 }, { 800, 500 }, { 750, 450 } };
    static const int which[3] = { KEY_START, KEY_END, KEY_MIDDLE };
    for (int i = 0; i < 3; i++) {
        x = (float)keys[i][0] + 3; y = (float)keys[i][1] - 4;
        snap_point(c, 10, &x, &y);
        CHECK(fabs(x - keys[i][0]) < 1e-3 && fabs(y - keys[i][1]) < 1e-3 && snap_hold().end.id == 77 && snap_hold().end.part == which[i]);
    }
    x = 850; y = 553;                                                   /* it does not go on past them */
    snap_point(c, 10, &x, &y);
    CHECK(x == 850 && y == 553);
    snap_ignore(3);
    x = 703; y = 396;
    snap_point(c, 10, &x, &y);
    CHECK(snap_hold().end.id != 77);
    snap_ignore(-1);
    dx = 597; dy = 353;                                                 /* the corner of a box in its end */
    snap_box(c, 10, box, &dx, &dy);
    CHECK(fabs(dx - 600) < 1e-6 && fabs(dy - 350) < 1e-6 && snap_hold().point);
    assist.to_guides = false;
    x = 703; y = 396;
    snap_point(c, 10, &x, &y);
    CHECK(x == 703 && y == 396);
    assist.snap = false;
    dx = 103;
    snap_box(c, 10, box, &dx, &dy);
    CHECK(dx == 103);
    canvas_free(c);

    /* rulers: numbers never too close, nor too far apart */
    for (int u = 0; u < UNIT_COUNT; u++)
        for (double z = .01; z < 64; z *= 1.3) {
            int parts;
            double k = unit_px((Unit)u, 300) * z, s = ruler_step((Unit)u, k, 56, &parts);
            if (!(s * k >= 56 - 1e-6 && (s * k <= 56 * 10 || u == UNIT_PX) && s * k / parts >= 4)) printf("%s x %.3f: %g in %d\n", unit_names[u], z, s, parts);
            CHECK(s * k >= 56 - 1e-6 && s * k / parts >= 4);
            CHECK(s * k <= 56 * 10 || u == UNIT_PX || (u == UNIT_IN && s <= 1. / 16));     /* as fine as they go */
        }
    return REPORT("snap");
}
