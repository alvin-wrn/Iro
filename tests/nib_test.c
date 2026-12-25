/* Brushes drawn point by point, and how they change as they go. */
#include "doc/edit.h"
#include "doc/paint.h"
#include "doc/stamp.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "test.h"

static void changed(bool s) { (void)s; }
static void refused(const char *why) { (void)why; }

static Nib *drawn(int w, int h, const char *rows)
{
    Nib *n = nib_new(w, h);
    for (int i = 0; i < w * h; i++) n->at[i] = rows[i] == '#' ? 255 : rows[i] == '-' ? 128 : 0;
    nib_settle(n);
    return n;
}

static bool like(const Nib *n, const char *rows)
{
    bool ok = (int)strlen(rows) == n->w * n->h;
    for (int i = 0; ok && i < n->w * n->h; i++) ok = (rows[i] == '#') == (n->at[i] == 255) && (rows[i] == '.') == !n->at[i];
    for (int i = 0; !ok && i < n->w * n->h; i++) printf("%c%s", n->at[i] == 255 ? '#' : n->at[i] ? '-' : '.', i % n->w == n->w - 1 ? "\n" : "");
    return ok;
}

static void matrix(void)
{
    /* the centre is that of what paints, and not of the matrix; what is empty does not count */
    Nib *n = drawn(6, 4, "......" ".#..#." ".#..-." "......");
    CHECK(n->cx == 3 && n->cy == 2 && fabsf(n->reach - (hypotf(1.5f, .5f) + .5f)) < .12f);
    Nib *seen = nib_ref(n), *own = n;
    CHECK(nib_own(&own) != seen && nib_same(own, seen));
    nib_draw(own, NIB_LINE, 0, 0, 5, 0, 255, true, 0);
    CHECK(like(own, "######" ".#..#." ".#..-." "......") && !nib_same(own, seen));
    nib_free(own);
    nib_free(seen);
    n = nib_new(5, 5);
    CHECK(n->reach == 0);
    nib_draw(n, NIB_OVAL, 0, 0, 4, 4, 255, true, 0);
    CHECK(like(n, ".-#-." "-###-" "#####" "-###-" ".-#-."));
    nib_draw(n, NIB_BOX, 0, 0, 4, 4, 0, true, 0);
    nib_draw(n, NIB_OVAL, 0, 0, 4, 4, 255, false, 0);
    CHECK(like(n, ".###." "#...#" "#...#" "#...#" ".###."));
    nib_draw(n, NIB_FILL, 2, 2, 0, 0, 128, true, 0);
    CHECK(like(n, ".###." "#---#" "#---#" "#---#" ".###."));
    nib_free(n);
    n = nib_new(4, 4);
    nib_draw(n, NIB_LINE, 0, 0, 1, 0, 255, true, NIB_SIDES | NIB_ENDS);
    CHECK(like(n, "####" "...." "...." "####"));
    nib_draw(n, NIB_LINE, 0, 1, 0, 1, 255, true, NIB_SIDES);
    Nib *t = nib_turn(n), *big = nib_resize(n, 8, 8), *back = nib_resize(big, 4, 4);
    CHECK(like(n, "####" "#..#" "...." "####") && like(t, "#.##" "#..#" "#..#" "#.##"));
    CHECK(nib_same(n, back) && big->at[0] == 255 && !big->at[8 * 5 + 1]);
    nib_free(n); nib_free(t); nib_free(big); nib_free(back);
    for (int s = 0; s < NIB_SHAPES; s++) {
        n = nib_shape(s, 32, 32);
        static float seg[4000][4];
        int k = nib_outline(n, seg, COUNT(seg));
        bool in = k > 8 && k < COUNT(seg);
        for (int i = 0; i < imin(k, COUNT(seg)); i++) in &= hypotf(seg[i][0], seg[i][1]) < 1.02f;
        if (!in) printf("%s: %d pieces\n", nib_shape_id(s), k);
        CHECK(in && n->reach > 12);
        nib_free(n);
    }
}

static void curve(void)
{
    Sway s = sway_usual(SWAY_ANGLE);
    CHECK(sway_idle(&s) && s.cycle == 16 && s.range == 90 && sway_at(&s, 7) == 0);
    s.at[1][1] = 90;
    CHECK(!sway_idle(&s) && fabsf(sway_at(&s, 8) - 45) < 1e-3f && fabsf(sway_at(&s, 24) - 45) < 1e-3f && sway_at(&s, 16) == 0);
    CHECK(sway_add(&s, .5f, 90) == 1 && fabsf(sway_at(&s, 12) - 90) < 1e-3f);
    sway_move(&s, 1, 5, 20);
    CHECK(s.at[1][0] < 1 && s.at[1][1] == 20);
    sway_move(&s, 0, .5f, -10);
    CHECK(s.at[0][0] == 0 && s.at[0][1] == -10);
    sway_remove(&s, 0);
    CHECK(s.n == 3);
    sway_remove(&s, 1);
    CHECK(s.n == 2);
    Sway all[SWAYS];
    for (int i = 0; i < SWAYS; i++) all[i] = sway_usual(i);
    float m[4], k;
    sway_form(all, 5, 10, m, &k);
    CHECK(m[0] == 10 && m[3] == 10 && m[1] == 0 && m[2] == 0 && k == 1 && sway_most(all) == 1);
    all[SWAY_ANGLE].at[0][1] = all[SWAY_ANGLE].at[1][1] = 90;
    all[SWAY_WIDTH].at[0][1] = all[SWAY_WIDTH].at[1][1] = 100;
    all[SWAY_FADE].at[0][1] = all[SWAY_FADE].at[1][1] = -50;
    sway_form(all, 5, 10, m, &k);
    CHECK(fabsf(m[0]) < 1e-4f && fabsf(m[2] - 20) < 1e-3f && fabsf(m[1] + 10) < 1e-3f && k == .5f && sway_most(all) == 2);
}

static u32 at(int x, int y)
{
    paint_wait();
    jobs_drain_ui();
    const Block *b = store_get(canvas_layer(project_canvas())->store, x / TILE, y / TILE);
    return b ? b->px[(y % TILE) * TILE + x % TILE] >> 24 : 0;
}

static Brush with(Nib *n, float size) { return (Brush){ .color = 0xFF000000, .size = size, .opacity = 1, .flow = 1, .spacing = .1f, .nib = n }; }

static void touch(const Brush *b, float x, float y) { paint_begin(b); paint_to(x, y); paint_end(); }

int main(void)
{
    matrix();
    curve();
    jobs_start(NULL);
    paint_start(&(PaintEvents){ changed, refused });
    Project *p = project_new("Nib", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("Canvas", 512, 512, 0, "Layer"), 0);
    paint_open(p);

    /* two islands: nothing between them, whatever the size; and the size is what they reach */
    Nib *two = drawn(4, 1, "#..-");
    Brush b = with(two, 200);
    touch(&b, 256, 256);
    CHECK(at(256, 256) == 0 && at(256 - 75, 256) == 255 && abs((int)at(256 + 75, 256) - 128) < 3);
    CHECK(at(256 - 97, 256) == 255 && at(256 - 102, 256) == 0 && at(256 + 103, 256) == 0);
    paint_undo();
    b.size = 8;
    touch(&b, 256, 256);
    CHECK(at(253, 256) > 100 && at(258, 256) > 50 && at(256, 230) == 0);
    paint_undo();
    /* what gets no more points is no less smooth: the edge of the disc is never far from the circle */
    Nib *disc = nib_shape(0, 32, 32);
    b = with(disc, 400);
    touch(&b, 256, 256);
    float least = 1e9f, most = 0;
    for (int i = 0; i < 180; i++) {
        float t = (float)i * IRO_PI / 90, r = 150;
        while (r < 240 && at((int)(256 + cosf(t) * r), (int)(256 + sinf(t) * r)) > 127) r += .5f;
        least = fmin2(least, r);
        most = fmax2(most, r);
    }
    printf("disc     of 32 by 32 points, 200 px: its edge from %.1f to %.1f\n", least, most);
    CHECK(least > 187 && most - least < 6 && most < 201.5f);
    paint_undo();

    /* a bar that turns a quarter every 100 pixels; the first touch is the beginning, wherever it is */
    Nib *bar = drawn(9, 1, "#########");
    Sway sway[SWAYS];
    for (int i = 0; i < SWAYS; i++) sway[i] = sway_usual(i);
    sway[SWAY_ANGLE].cycle = 200;
    sway[SWAY_ANGLE].at[1][1] = 180;
    b = with(bar, 80);
    b.sway = sway;
    b.spacing = 1.25f;                              /* one each 100 */
    paint_begin(&b);
    sway[SWAY_ANGLE].at[1][1] = 0;                  /* what it was given stays as it was */
    paint_to(100, 256);
    paint_to(160, 256);
    paint_to(330, 256);
    paint_end();
    CHECK(at(70, 256) == 255 && at(100, 230) == 0);
    CHECK(at(200, 230) == 255 && at(170, 256) == 0);
    CHECK(at(270, 256) == 255 && at(300, 230) == 0);
    paint_undo();

    /* one that paints nothing leaves nothing to undo */
    Nib *none = nib_new(8, 8);
    b = with(none, 50);
    touch(&b, 256, 256);
    paint_wait();
    CHECK(!paint_can_undo() && at(256, 256) == 0);

    /* and it is fast */
    Nib *spray = nib_shape(NIB_SPRAY, 64, 64);
    b = with(spray, 300);
    b.sway = sway;
    paint_wait();
    double t = clock_now();
    paint_begin(&b);
    for (int i = 0; i < 40; i++) paint_to(100 + (float)i * 8, 256);
    paint_end();
    paint_wait();
    printf("nib      a stroke of 312 px, 300 px wide: %.1f ms\n", (clock_now() - t) * 1000);
    Stamp s = { 0 };
    t = clock_now();
    stamp_make(&s, spray, 1000);
    printf("nib      made ready for 2000 px: %.1f ms\n", (clock_now() - t) * 1000);
    stamp_free(&s);
    paint_stop();
    nib_free(two); nib_free(disc); nib_free(bar); nib_free(none); nib_free(spray);
    jobs_stop();
    return REPORT("nib");
}
