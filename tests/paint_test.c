/* Paints for real, on the threads it uses in the program. */
#include "doc/history.h"
#include "doc/paint.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "test.h"

static void nothing(void) { }

static u32 at(int x, int y)
{
    u32 c = 0;
    CHECK(doc_pick(doc_current(), x, y, &c));
    return c;
}

static int tiles_used(void)
{
    const Doc *d = doc_current();
    int n = 0;
    for (int i = 0; i < d->tw * d->th; i++) n += d->tiles[i].px != NULL;
    return n;
}

static void settle(void) { paint_wait(); jobs_drain_ui(); }

static void half(u32 *px, int stride, int x, int y, int w, int h, void *user)
{
    (void)x; (void)y; (void)user;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) px[j * stride + i] = 0xFF808080;
}

int main(void)
{
    jobs_start(nothing);
    paint_start(nothing);
    paint_open(doc_new(4000, 3000, 0xFFFFFFFF));
    settle();
    CHECK(doc_current() && doc_current()->w == 4000);
    CHECK(tiles_used() == 0);                       /* a new canvas takes no memory */
    CHECK(at(10, 10) == 0xFFFFFFFF);

    const Brush red = { 0xFFFF0000, 40, 1, 1, 1, .1f, false }, half_red = { 0xFFFF0000, 40, 1, .5f, 1, .1f, false }, eraser = { 0, 40, 1, 1, 1, .1f, true };
    paint_begin(&red);
    paint_to(100, 100);
    paint_to(900, 100);
    paint_end();
    settle();
    CHECK(at(500, 100) == 0xFFFF0000);
    CHECK(at(500, 200) == 0xFFFFFFFF);
    CHECK(tiles_used() == 4);                       /* only those it went over */
    CHECK(paint_can_undo() && !paint_can_redo());

    paint_undo();
    settle();
    CHECK(at(500, 100) == 0xFFFFFFFF && !paint_can_undo() && paint_can_redo());
    paint_redo();
    settle();
    CHECK(at(500, 100) == 0xFFFF0000);

    /* the opacity is that of the whole stroke, however many times it goes over */
    paint_begin(&half_red);
    paint_to(300, 1000);
    for (int i = 0; i < 6; i++) paint_to(i & 1 ? 300.f : 800.f, 1000);
    paint_end();
    settle();
    u32 c = at(500, 1000);
    CHECK((c >> 16 & 255) == 255 && abs((int)(c & 255) - 128) <= 2);

    paint_begin(&eraser);
    paint_to(500, 100);
    paint_end();
    settle();
    CHECK(at(500, 100) >> 24 == 0 && at(800, 100) == 0xFFFF0000);

    /* outside the picture nothing happens, and nothing breaks */
    paint_begin(&red);
    paint_to(-500, -500);
    paint_to(9000, 9000);
    paint_end();
    settle();
    CHECK(at(1500, 1500) == 0xFFFF0000);

    paint_filter(half, NULL);
    settle();
    CHECK(at(3999, 2999) == 0xFF808080 && at(0, 0) == 0xFF808080);
    paint_undo();
    settle();
    CHECK(at(3999, 2999) == 0xFFFFFFFF);

    /* how long a big, soft brush takes; printed, not judged: machines differ */
    const Brush big = { 0xFF3060C0, 500, 0, 1, .5f, .05f, false };
    double t = clock_now();
    paint_begin(&big);
    paint_to(300, 300);
    paint_to(3700, 2700);
    paint_end();
    settle();
    printf("paint    a soft stroke of 500 px over 4160 px: %.0f ms, %d workers\n", (clock_now() - t) * 1000, jobs_workers());

    paint_open(NULL);
    settle();
    CHECK(!doc_current());
    paint_stop();
    jobs_stop();
    return REPORT("paint");
}
