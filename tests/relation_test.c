/* What ties guides, layers and the origin together, and layers that show others. */
#include "core/str.h"
#include "doc/dress.h"
#include "doc/edit.h"
#include "doc/live.h"
#include "doc/paint.h"
#include "files/project_file.h"
#include "fx/fx.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "platform/fs.h"
#include "test.h"

static void nothing(void) { }
static void changed(bool structure) { (void)structure; }
static const char *why_not;
static void refused(const char *why) { why_not = why; }
static const Canvas *now(void) { paint_wait(); jobs_drain_ui(); return project_canvas(); }
static const Guide *g_(int i) { return &now()->guide.v[i]; }
static const Relation *r_(int i) { return &now()->relation.v[i]; }
static const Layer *l_(int i) { return &now()->layer.v[i]; }
static bool near_(double a, double b, double e) { return fabs(a - b) <= e; }
static bool said(const char *s) { now(); bool y = why_not && !strcmp(why_not, s); why_not = NULL; return y; }

static void open_new(int w, int h)
{
    Project *p = project_new("t", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("c", w, h, 0, "a"), 0);
    paint_open(p);
    now();
    why_not = NULL;
}

static void guide(Guide g) { edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = -1, .guide = g }); now(); }
static void vertical(double at) { guide(guide_line(at, 300, 90)); }
static void line(double x, double y, double angle) { guide((Guide){ .shape = GUIDE_LINE, .x = x, .y = y, .angle = angle }); }
static void circle(double x, double y, double r) { guide((Guide){ .shape = GUIDE_ARC, .x = x, .y = y, .radius = r, .sweep = 360 }); }
static End gu(int i) { return (End){ .kind = END_GUIDE, .id = g_(i)->id }; }
static End la(int i) { return (End){ .kind = END_LAYER, .id = l_(i)->id }; }
static const End origin = { .kind = END_ORIGIN };
static void tie(RelationKind k, End a, End b, double v, Along along)
{
    edit_do((Edit){ .kind = EDIT_RELATION_ADD, .relation = { .kind = k, .a = a, .b = b, .value = v, .along = along }, .b = 4, .c = 4 });
    now();
}
static void value(int i, double v) { edit_do((Edit){ .kind = EDIT_RELATION_VALUE, .a = (int)r_(i)->id, .v = v }); now(); }
static void put(int i, Guide g, u32 gesture) { edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = i, .guide = g, .gesture = gesture }); now(); }
static void to(int i, double at, u32 gesture) { edit_do((Edit){ .kind = EDIT_GUIDE_MOVE, .a = i, .v = at, .gesture = gesture }); now(); }

/* Is every relation of the canvas true? */
static bool all_true(void)
{
    const Canvas *c = now();
    bool good = true;
    for (int i = 0; i < c->relation.n; i++) {
        double v = -1;
        const Relation *r = &c->relation.v[i];
        good &= relation_measure(c, 1, r, &v);
        if (r->kind == REL_DISTANCE || r->kind == REL_ANGLE) good &= near_(v, r->value, 1e-4) || (r->kind == REL_ANGLE && near_(fabs(v - r->value), 180, 1e-4));
        if (r->kind == REL_TANGENT && c->guide.n > 1) {
            const Guide *a = &c->guide.v[canvas_find_guide(c, r->a.id)], *b = &c->guide.v[canvas_find_guide(c, r->b.id)], *t = a;
            double x, y;
            if (a->shape == GUIDE_ARC && b->shape == GUIDE_ARC) good &= near_(hypot(a->x - b->x, a->y - b->y), r->inside ? fabs(a->radius - b->radius) : a->radius + b->radius, 1e-4);
            else {
                if (a->shape == GUIDE_ARC) { a = b; b = t; }
                good &= near_(guide_closest(a, 1, b->x, b->y, &x, &y), b->radius, 1e-4);
            }
        }
    }
    return good;
}

static void distances(void)
{
    open_new(800, 600);
    vertical(100); vertical(250); vertical(400);
    tie(REL_DISTANCE, gu(0), gu(1), NAN, 0);
    CHECK(now()->relation.n == 1 && r_(0)->value == 150);
    /* the first stays, the second goes */
    value(0, 200);
    CHECK(g_(0)->x == 100 && g_(1)->x == 300 && r_(0)->value == 200);
    /* either one takes the other with it, and in a gesture nothing is added twice */
    for (int i = 1; i <= 5; i++) to(0, 100 + i * 10, 9);
    CHECK(g_(0)->x == 150 && g_(1)->x == 350);
    to(1, 220, 0);
    CHECK(g_(0)->x == 20 && g_(1)->x == 220 && g_(2)->x == 400);
    paint_undo(); paint_undo();
    CHECK(g_(0)->x == 100 && g_(1)->x == 300);
    /* to the other side */
    value(0, -50);
    CHECK(g_(1)->x == 50 && r_(0)->value == 50);
    value(0, 60);
    CHECK(g_(1)->x == 40);
    /* the origin does not move, and a chain hangs from it */
    tie(REL_DISTANCE, origin, gu(0), NAN, 0);
    CHECK(r_(1)->value == 100);
    to(0, 500, 0);
    CHECK(g_(0)->x == 100 && g_(1)->x == 40);
    to(1, 300, 0);
    CHECK(g_(0)->x == 100 && g_(1)->x == 40);
    value(1, 120);
    CHECK(g_(0)->x == 120 && g_(1)->x == 60 && all_true());
    /* one that says another thing is refused, and which one is in the way is known */
    tie(REL_DISTANCE, origin, gu(1), 90, 0);
    CHECK(said("relation.against") && now()->relation.n == 2 && g_(1)->x == 60);
    u32 id[BLAMED_MOST], when;
    CHECK(edit_blamed(id, &when) == 2 && when > 0);
    tie(REL_DISTANCE, origin, gu(1), NAN, 0);           /* one that says the same is not */
    CHECK(now()->relation.n == 3 && !why_not);
    tie(REL_DISTANCE, gu(1), origin, NAN, 0);
    CHECK(said("relation.already") && now()->relation.n == 3);
    tie(REL_PARALLEL, gu(0), gu(0), 0, 0);
    CHECK(said("relation.senseless"));
    edit_do((Edit){ .kind = EDIT_GUIDE_DELETE, .a = 1 });
    CHECK(now()->relation.n == 1 && now()->guide.n == 2);
    /* the canvas around changes what is measured from the origin */
    edit_do((Edit){ .kind = EDIT_CANVAS_SIZE, .a = 900, .b = 600, .c = 30, .d = 0 });
    CHECK(g_(0)->x == 150 && r_(0)->value == 150 && all_true());
    edit_do((Edit){ .kind = EDIT_CANVAS_TURN, .a = TURN_RIGHT });
    CHECK(!g_(0)->angle && g_(0)->y == 150 && all_true());
    edit_do((Edit){ .kind = EDIT_CANVAS_TURN, .a = TURN_FLIP_V });
    CHECK(g_(0)->y == 750 && r_(0)->value == 750);
}

static void angles(void)
{
    open_new(1000, 1000);
    line(300, 300, 20); line(600, 500, 100); circle(500, 200, 80);
    /* what is not parallel gives its angle */
    tie(REL_DISTANCE, gu(0), gu(1), NAN, 0);
    CHECK(r_(0)->kind == REL_ANGLE && near_(r_(0)->value, 80, 1e-6));
    value(0, 45);
    CHECK(near_(g_(0)->angle, 20, 1e-6) && near_(g_(1)->angle, 65, 1e-6) && g_(1)->x == 600);
    Guide g = *g_(1);
    for (int i = 1; i <= 30; i++) { g.angle = 65 + i * 7; put(1, g, 21); }
    CHECK(near_(g_(1)->angle, 95, 1e-6) && near_(g_(0)->angle, 50, 1e-6) && all_true());
    /* moving it without turning does not touch the other */
    g = *g_(1); g.x += 50; put(1, g, 0);
    CHECK(g_(0)->x == 300 && near_(g_(0)->angle, 50, 1e-9));
    edit_do((Edit){ .kind = EDIT_RELATION_DELETE });
    tie(REL_SQUARE, gu(0), gu(1), 0, 0);
    CHECK(near_(fabs(g_(0)->angle - g_(1)->angle), 90, 1e-6) && near_(g_(0)->angle, 50, 1e-6));
    /* a line that has to touch the circle goes to it and does not turn */
    tie(REL_TANGENT, gu(2), gu(0), 0, 0);
    CHECK(all_true() && near_(g_(0)->angle, 50, 1e-6) && g_(2)->x == 500);
    for (int i = 1; i <= 40; i++) { g = *g_(2); g.x = 500 + i * 9; g.y = 200 + i * 13; put(2, g, 33); }
    CHECK(g_(2)->x == 860 && g_(2)->y == 720 && all_true() && near_(g_(0)->angle, 50, 1e-4));
    /* turning it, all the way round, it stays on its side */
    bool ok = true;
    double a0 = g_(0)->angle;
    for (int i = 1; i <= 72; i++) { g = *g_(0); g.angle = a0 + i * 5; put(0, g, 34); ok &= all_true(); }
    CHECK(ok);
    /* parallel at a distance, both at once */
    edit_do((Edit){ .kind = EDIT_RELATION_DELETE });
    tie(REL_PARALLEL, gu(0), gu(1), 0, 0);
    tie(REL_DISTANCE, gu(0), gu(1), 120, 0);
    CHECK(now()->relation.n == 2 && r_(1)->kind == REL_DISTANCE && all_true());
    g = *g_(0); g.angle += 33; g.x += 70; put(0, g, 0);
    CHECK(all_true());
    tie(REL_SQUARE, gu(0), gu(1), 0, 0);
    CHECK(said("relation.against") && now()->relation.n == 2);
    tie(REL_ANGLE, origin, gu(0), 30, 0);
    CHECK(near_(g_(0)->angle, 30, 1e-6) && near_(g_(1)->angle, 30, 1e-6) && all_true());
}

static void circles(void)
{
    open_new(1000, 1000);
    circle(200, 200, 100); circle(500, 200, 50); circle(230, 210, 40);
    tie(REL_TANGENT, gu(0), gu(1), 0, 0);
    tie(REL_TANGENT, gu(0), gu(2), 0, 0);
    CHECK(!r_(0)->inside && r_(1)->inside && all_true() && g_(1)->x == 350 && g_(0)->x == 200);
    Guide g = *g_(0); g.radius = 140; put(0, g, 0);
    CHECK(all_true() && g_(0)->radius == 140 && g_(2)->radius == 40);
    /* a chain of circles, a line over them and the origin */
    line(100, 500, 0);
    tie(REL_TANGENT, gu(3), gu(1), 0, 0);
    tie(REL_TANGENT, gu(3), gu(0), 0, 0);
    CHECK(all_true());
    g = *g_(1); g.x += 130; g.y -= 50; put(1, g, 0);
    CHECK(all_true() && near_(g_(1)->x, g.x, 1e-3));
    circle(700, 700, 20); circle(710, 720, 90);
    tie(REL_PARALLEL, gu(4), gu(5), 0, 0);
    CHECK(g_(5)->x == 700 && g_(5)->y == 700);
    tie(REL_SQUARE, gu(4), gu(3), 0, 0);
    double x, y;
    CHECK(guide_closest(g_(3), 1, g_(4)->x, g_(4)->y, &x, &y) < 1e-4 && all_true());
}

/* A curve goes as it is, and is touched by lines and circles. */
static void curves(void)
{
    for (int k = 0; k < CURVE_KINDS; k++) {
        double pt[7][2] = { { 100, 300 }, { 160, 180 }, { 240, 210 }, { 300, 320 }, { 360, 430 }, { 430, 400 }, { 500, 300 } }, x, y;
        open_new(800, 600);
        guide((Guide){ .shape = GUIDE_CURVE, .curve = curve_new((CurveKind)k, false, pt, 7) });
        line(300, 40, 5);
        circle(600, 100, 40);
        tie(REL_TANGENT, gu(0), gu(1), 0, 0);
        tie(REL_TANGENT, gu(2), gu(0), 0, 0);
        CHECK(!why_not && now()->relation.n == 2);
        for (int turn = 0; turn < 3; turn++) {
            /* no point of the curve is at the other side of the line, and the nearest is on it */
            double least = 1e9;
            const Guide *l = g_(1), *c = g_(0);
            for (int i = 0; i <= 2000; i++) { guide_point(c, 1, c->curve->pieces * i / 2000., &x, &y); least = fmin(least, guide_closest(l, 1, x, y, &x, &y)); }
            CHECK(least < 1e-2);
            CHECK(near_(guide_closest(c, 1, g_(2)->x, g_(2)->y, &x, &y), 40, 1e-4));
            /* it has not changed its shape */
            CHECK(near_(hypot(c->curve->pt[6][0] - c->curve->pt[0][0], c->curve->pt[6][1] - c->curve->pt[0][1]), 400, 1e-4));
            Guide g = *g_(turn);
            guide_hold(&g);
            guide_move(&g, (const double[6]){ 1, 0, 60, 0, 1, 35 }, 1);
            put(turn, g, 0);
            CHECK(!why_not);
        }
        tie(REL_PARALLEL, gu(0), gu(1), 0, 0);
        CHECK(said("relation.senseless"));
    }
}

static void many(void)
{
    open_new(4000, 1000);
    for (int i = 0; i < 40; i++) { if (i % 2) circle(i * 60, 300 + i % 7, 20 + i % 5); else line(i * 60, 300, 90 + i % 3); }
    for (int i = 0; i + 1 < 40; i++) tie(REL_TANGENT, gu(i), gu(i + 1), 0, 0);
    CHECK(all_true() && now()->relation.n == 39);
    double t = clock_now();
    Guide g = *g_(0);
    for (int i = 1; i <= 20; i++) { g.x += 10; put(0, g, 5); }
    printf("relation 40 guides tied in a chain: %.2f ms for each step\n", (clock_now() - t) * 50);
    CHECK(all_true());
}

static void stroke(float x0, float y0, float x1, float y1, u32 color)
{
    paint_begin(&(Brush){ .size = 20, .hardness = 1, .opacity = 1, .flow = 1, .spacing = .1f, .color = color });
    paint_to(x0, y0);
    paint_to(x1, y1);
    paint_end();
    now();
}

static u32 pixel(const Store *s, int x, int y) { const Block *b = store_get(s, x >> 8, y >> 8); return b ? b->px[(y & 255) * TILE + (x & 255)] : 0; }

static void layers(void)
{
    int box[4], was[4];
    open_new(1200, 900);
    stroke(100, 100, 200, 100, 0xFFFF0000);
    edit_do((Edit){ .kind = EDIT_LAYER_ADD, .text = "b" });
    stroke(500, 400, 600, 500, 0xFF00FF00);
    tie(REL_DISTANCE, la(0), la(1), NAN, ALONG_X);
    tie(REL_DISTANCE, la(0), la(1), NAN, ALONG_Y);
    CHECK(near_(r_(0)->value, 400, 1) && near_(r_(1)->value, 350, 1));
    store_bounds(l_(1)->store, was);
    for (int i = 1; i <= 4; i++) edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = l_(0)->id, .a = i * 10, .b = i * 5, .gesture = 3 });
    store_bounds(l_(1)->store, box);
    CHECK(box[0] == was[0] + 40 && box[1] == was[1] + 20 && all_true());
    paint_undo();
    store_bounds(l_(1)->store, box);
    CHECK(!memcmp(box, was, sizeof box) && all_true());
    /* painting on it does not move the other */
    stroke(700, 700, 800, 800, 0xFF00FF00);
    CHECK(all_true() && store_bounds(l_(0)->store, box) && box[0] < 100);
    /* half a pixel is not lost */
    store_bounds(l_(1)->store, was);
    double v = r_(0)->value;
    for (int i = 1; i <= 4; i++) value(0, v + i * .5);
    store_bounds(l_(1)->store, box);
    CHECK(box[0] == was[0] + 2 && l_(1)->rest[0] == 0 && all_true());
    /* one that is locked does not go: the other has to stay too */
    edit_do((Edit){ .kind = EDIT_LAYER_LOCKED, .layer = l_(0)->id, .a = 1 });
    edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = l_(1)->id, .a = 50, .b = 0 });
    store_bounds(l_(1)->store, was);
    CHECK(!memcmp(box, was, sizeof box));
    edit_do((Edit){ .kind = EDIT_LAYER_LOCKED, .layer = l_(0)->id });
    edit_do((Edit){ .kind = EDIT_RELATION_DELETE });

    /* guides that go with a layer, and circles that touch although nothing round is painted */
    circle(150, 100, 60); circle(550, 450, 90);
    edit_do((Edit){ .kind = EDIT_GUIDE_LAYER, .a = 0, .b = (int)l_(0)->id });
    edit_do((Edit){ .kind = EDIT_GUIDE_LAYER, .a = 1, .b = (int)l_(1)->id });
    store_bounds(l_(0)->store, was);
    tie(REL_TANGENT, gu(0), gu(1), 0, 0);
    CHECK(all_true() && store_bounds(l_(0)->store, box) && !memcmp(box, was, sizeof box) && g_(0)->x == 150);
    edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = l_(0)->id, .a = 200, .b = 0 });
    CHECK(near_(g_(0)->x, 350, 1e-9) && all_true());
    int b2[4];
    store_bounds(l_(1)->store, b2);
    CHECK(near_(g_(1)->x - (b2[0] + b2[2]) / 2.0, l_(1)->rest[0] + g_(1)->x - (b2[0] + b2[2]) / 2.0 - l_(1)->rest[0], 1e-9) && fabs(l_(1)->rest[0]) <= .5);
    /* square lines on two layers: one has to turn */
    line(300, 100, 10); line(550, 400, 40);
    edit_do((Edit){ .kind = EDIT_GUIDE_LAYER, .a = 2, .b = (int)l_(0)->id });
    edit_do((Edit){ .kind = EDIT_GUIDE_LAYER, .a = 3, .b = (int)l_(1)->id });
    tie(REL_SQUARE, gu(2), gu(3), 0, 0);
    CHECK(!why_not && near_(g_(2)->angle, 10, 1e-6) && near_(g_(3)->angle, 100, 1e-6) && all_true());
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .layer = l_(0)->id, .m = { -30, 1, 1 }, .b = 1 });
    CHECK(near_(g_(2)->angle, 40, 1e-5) && near_(g_(3)->angle, 130, 1e-5) && all_true());
    u32 gone = l_(1)->id;
    edit_do((Edit){ .kind = EDIT_CANVAS_COPY, .text = " 2" });
    const Canvas *c = now();
    CHECK(c->relation.n == 2 && c->guide.v[3].layer == c->layer.v[1].id && c->layer.v[1].id != gone && all_true());
    edit_do((Edit){ .kind = EDIT_LAYER_DELETE, .layer = l_(1)->id });
    CHECK(now()->relation.n == 2 && !g_(3)->layer);
}

/* The one that shows it is what it should be. */
static bool shows(int i, int of)
{
    const Canvas *c = now();
    const Layer *l = &c->layer.v[i], *s = &c->layer.v[of];
    Affine a;
    memcpy(a.m, l->live.m, sizeof a.m);
    bool plain = a.m[0] == floor(a.m[0]) && a.m[1] == floor(a.m[1]) && a.m[2] == floor(a.m[2]) && a.m[5] == floor(a.m[5]);
    Store *t = store_affine(s->store, &a, !plain, c->tw, c->th);
    int off = 0, some = 0;
    for (int y = 0; y < c->h; y++) for (int x = 0; x < c->w; x++) { u32 p = pixel(t, x, y); off += p != pixel(l->store, x, y); some += p != 0; }
    store_free(t);
    if (off) printf("relation %d pixels are not the same\n", off);
    if (l->fx) {
        Store *f = fx_render(l->store, l->fx, c->tw, c->th);
        for (int y = 0; y < c->h; y += 3) for (int x = 0; x < c->w; x += 3) for (int k = 0; k < 32; k += 8) off += abs((int)(pixel(f, x, y) >> k & 255) - (int)(pixel(l->shown, x, y) >> k & 255)) > 1;
        store_free(f);
        if (off) printf("relation its effects are old\n");
    }
    return !off && some;
}

static void lives(void)
{
    open_new(900, 700);
    stroke(100, 100, 200, 150, 0xFFFF0000);
    u32 a = l_(0)->id;
    edit_do((Edit){ .kind = EDIT_LAYER_LIVE, .live = { .flip = true, .x = 30 }, .b = 1, .text = " m" });
    CHECK(now()->layer.n == 2 && l_(1)->live.of == a && now()->active == 1 && shows(1, 0));
    /* what is painted on either is seen on both */
    edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = a });
    stroke(60, 300, 260, 320, 0xFF0000FF);
    CHECK(shows(1, 0));
    edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = l_(1)->id });
    u32 before = pixel(l_(0)->store, 150, 400);
    int mx = (int)l_(1)->live.m[2] - 150;
    stroke((float)mx, 400, (float)mx - 5, 400, 0xFF00FF00);
    CHECK(!before && pixel(l_(0)->store, 150, 400) == 0xFF00FF00 && pixel(l_(1)->store, mx, 400) == 0xFF00FF00 && shows(1, 0));
    paint_undo();
    CHECK(!pixel(l_(0)->store, 150, 400) && shows(1, 0));
    paint_undo(); paint_undo(); paint_undo();
    CHECK(now()->layer.n == 1);
    paint_redo(); paint_redo(); paint_redo();
    CHECK(now()->layer.n == 2 && shows(1, 0));
    /* the effects too, also while painting, and also turned and bigger */
    Effects one = { .n = 1 };
    one.v[0] = fx_usual(FX_HALO);
    edit_do((Edit){ .kind = EDIT_LAYER_EFFECTS, .layer = l_(1)->id, .fx = effects_new(&one) });
    CHECK(l_(0)->fx && l_(1)->fx && l_(1)->shown && shows(1, 0));
    Live v = l_(1)->live;
    v.angle = 25; v.size = 1.2; v.x = 250;
    edit_do((Edit){ .kind = EDIT_LAYER_LIVE, .a = 1, .layer = l_(1)->id, .live = v });
    CHECK(shows(1, 0) && near_(l_(1)->live.angle, 25, 1e-9));
    stroke(400, 500, 500, 520, 0xFFFFFF00);
    CHECK(shows(1, 0));
    /* moving the first takes the second; the second goes alone */
    double x = l_(1)->live.x, m2 = l_(1)->live.m[2];
    edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = a, .a = 20, .b = 10 });
    CHECK(near_(l_(1)->live.x, x, 1e-6) && !near_(l_(1)->live.m[2], m2, 1) && shows(1, 0));
    for (int i = 1; i < 4; i++) edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = l_(1)->id, .a = i * 10, .b = 0, .gesture = 8 });
    CHECK(near_(l_(1)->live.x, x + 30, 1e-6) && shows(1, 0));
    edit_do((Edit){ .kind = EDIT_LAYER_TURN, .layer = a, .a = TURN_RIGHT });
    CHECK(shows(1, 0) && near_(l_(1)->live.angle, 25 - 180, 1e-6));        /* both together: the mirror is now upright */
    edit_do((Edit){ .kind = EDIT_CANVAS_SIZE, .a = 1000, .b = 800, .c = 50, .d = 20 });
    CHECK(shows(1, 0));
    /* masks */
    edit_select((Selection){ .kind = SELECT_ALL }, 0);
    edit_do((Edit){ .kind = EDIT_LAYER_MASK, .layer = a, .a = 1 });
    CHECK(l_(1)->mask != NULL);
    edit_do((Edit){ .kind = EDIT_LAYER_MASK, .layer = l_(1)->id });
    edit_select((Selection){ .kind = SELECT_NONE }, 0);
    CHECK(!l_(1)->mask && !l_(0)->mask);
    /* in a guide */
    vertical(500);
    v = l_(1)->live; v.axis = g_(0)->id;
    edit_do((Edit){ .kind = EDIT_LAYER_LIVE, .a = 1, .layer = l_(1)->id, .live = v });
    CHECK(shows(1, 0) && l_(1)->live.m[0] == -1 && l_(1)->live.m[2] == 1000);
    to(0, 450, 0);
    CHECK(shows(1, 0) && l_(1)->live.m[2] == 900);
    edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = l_(1)->id, .a = 5, .b = 0 });
    CHECK(said("live.on.guide"));

    char path[MAX_PATH + 40];
    const char *why;
    int missing;
    line(100, 100, 30); circle(300, 300, 50);
    tie(REL_TANGENT, gu(1), gu(2), 0, 0);
    tie(REL_DISTANCE, la(0), gu(1), NAN, 0);
    edit_do((Edit){ .kind = EDIT_GUIDE_LAYER, .a = 1, .b = (int)l_(0)->id });
    CHECK(now()->relation.n == 2);
    GetTempPathA(MAX_PATH, path);
    snprintf(path + strlen(path), 40, "iro_rel_%lu.iro", GetCurrentProcessId());
    CHECK(project_save(project_current(), path, &missing));
    Project *p = project_load(path, &why);
    CHECK(p != NULL);
    if (p) {
        const Canvas *c = p->canvas.v[0], *old = now();
        CHECK(c->relation.n == 2 && c->relation.v[0].kind == REL_TANGENT && c->relation.v[1].a.kind == END_LAYER && near_(c->relation.v[1].value, old->relation.v[1].value, 1e-6));
        CHECK(c->guide.n == 3 && canvas_find_guide(c, c->relation.v[0].b.id) == 2 && c->guide.v[1].layer == c->layer.v[0].id);
        CHECK(c->layer.v[1].live.of == c->layer.v[0].id && c->layer.v[1].live.axis == c->guide.v[0].id && !memcmp(c->layer.v[1].live.m, old->layer.v[1].live.m, sizeof(double) * 6));
        project_free(p);
    }
    fs_remove(path);
    /* without its guide it stays; without the other it is its own */
    edit_do((Edit){ .kind = EDIT_GUIDE_DELETE, .a = 0 });
    CHECK(!l_(1)->live.axis && l_(1)->live.of && l_(1)->live.m[2] == 900 && shows(1, 0));
    edit_do((Edit){ .kind = EDIT_LAYER_DELETE, .layer = a });
    CHECK(now()->layer.n == 1 && !l_(0)->live.of && store_bytes(l_(0)->store) > 0);
}

int main(void)
{
    jobs_start(nothing);
    paint_start(&(PaintEvents){ changed, refused });
    distances();
    angles();
    circles();
    curves();
    many();
    layers();
    lives();
    paint_stop();
    project_set_current(NULL);
    jobs_stop();
    return REPORT("relation");
}
