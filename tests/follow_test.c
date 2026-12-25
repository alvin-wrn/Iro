/* Strokes that go along the guides. */
#include "canvas/follow.h"
#include "test.h"

static float got[20000][2];
static int n;
static void put(float x, float y, float p) { (void)p; if (n < COUNT(got)) { got[n][0] = x; got[n][1] = y; n++; } }

/* How far from the guide it was at most, from the point `from` on. */
static double apart(const Guide *g, int from)
{
    double most = 0, x, y;
    for (int i = from; i < n; i++) most = fmax(most, guide_closest(g, 1, got[i][0], got[i][1], &x, &y));
    return most;
}

static double longest(void)
{
    double most = 0;
    for (int i = 1; i < n; i++) most = fmax(most, hypot(got[i][0] - got[i - 1][0], got[i][1] - got[i - 1][1]));
    return most;
}

int main(void)
{
    Canvas *c = canvas_make("c", 1000, 1000, 0, "l");
    double (*pt)[2] = mem_alloc(5 * sizeof *pt);
    static const double noodle[5][2] = { { 100, 200 }, { 250, 420 }, { 400, 180 }, { 560, 430 }, { 700, 210 } };
    memcpy(pt, noodle, sizeof noodle);
    Guide g = { .shape = GUIDE_CURVE, .x = 100, .y = 200, .curve = curve_new(CURVE_THROUGH, false, pt, 5), .id = 7 };
    if (!g.curve) return 1;
    vec_push(&c->guide, g);
    /* a hand that shakes, with few places of the mouse: it is on the curve all the way */
    follow_begin();
    for (int i = 0; i <= 60; i++) {
        double x, y, t = 4. * i / 60;
        guide_point(&g, 1, t, &x, &y);
        follow_to(c, 1, 8, 2, (float)(x + 5 * sin(i * 1.7)), (float)(y + 6 * cos(i * 2.3)), 1, false, put);
        CHECK(follow_guide() == 0);
    }
    printf("follow   along a curve with a hand that is 7 px off: %.4f px off, %d places\n", apart(&g, 0), n);
    CHECK(apart(&g, 0) < .01 && longest() < 8);

    /* one that goes across is as the hand made it */
    n = 0;
    follow_begin();
    for (int i = 0; i <= 40; i++) follow_to(c, 1, 8, 2, (float)(200 + i * 5), 300, 1, false, put);
    bool same = true;
    for (int i = 0; i < n; i++) same &= got[i][1] == 300;
    CHECK(same && n == 41);

    /* one that comes to go along it is taken without a jump, and let go without another */
    Guide line = guide_line(0, 700, 0);
    line.id = 8;
    vec_push(&c->guide, line);
    n = 0;
    follow_begin();
    int in_ = 0;
    for (int i = 0; i <= 200; i++) {
        float x = 50 + (float)i * 3, y = i < 40 ? 660 + (float)i : i < 120 ? 704 : 704 + (float)(i - 120) * 1.5f;
        follow_to(c, 1, 8, 2, x, y, 1, false, put);
        if (i == 100) { in_ = n; CHECK(follow_guide() == 1 && got[n - 1][1] == 700); }
    }
    CHECK(in_ && follow_guide() == -1 && fabsf(got[n - 1][1] - 824) < .01f && longest() < 5);

    /* it is let go when it is asked, and at the beginning it goes to the nearest one */
    n = 0;
    follow_begin();
    follow_to(c, 1, 8, 2, 300, 706, 1, false, put);
    CHECK(got[0][1] == 700);
    for (int i = 1; i < 60; i++) follow_to(c, 1, 8, 2, 300 + (float)i * 2, 706, 1, true, put);
    CHECK(got[n - 1][1] == 706 && follow_guide() == -1);
    n = 0;
    follow_begin();
    follow_to(c, 1, 8, 2, 300, 706, 1, true, put);
    CHECK(got[0][1] == 706);

    /* one that is hidden does nothing */
    c->guide.v[1].hidden = true;
    n = 0;
    follow_begin();
    follow_to(c, 1, 8, 2, 300, 706, 1, false, put);
    double x, y;
    CHECK(got[0][1] == 706 && !follow_near(c, 1, 8, 300, 706, &x, &y));
    canvas_free(c);
    return REPORT("follow");
}
