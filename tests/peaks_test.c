/* The opacity of a brush held by a few points, and the relief where they are moved. */
#include "core/scatter.h"
#include "doc/peaks.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "test.h"
#include "ui/relief.h"

static void nothing(void) { }
static int cell(const Nib *n, float x, float y) { return n->at[(int)y * n->w + (int)x]; }

static void scattered(void)
{
    const float at[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { -.4f, -.3f } };
    float w[4], room[5];
    Scatter *s = scatter_new(at, 4, .2);
    for (int i = 0; i < 4; i++) { scatter_at(s, at[i][0], at[i][1], w, room); CHECK(fabsf(w[i] - 1) < 1e-3f); }
    for (int k = 0; k < 200; k++) {
        float sum = 0;
        scatter_at(s, (float)(k % 20) / 10 - 1, (float)(k / 20) / 5 - 1, w, room);
        for (int i = 0; i < 4; i++) { CHECK(w[i] >= 0); sum += w[i]; }
        CHECK(fabsf(sum - 1) < 1e-4f);
    }
    scatter_free(s);
}

static void points(void)
{
    Peaks p = { 0 };
    /* a disc: its middle and around it */
    Nib *n = nib_shape(0, 48, 48);
    peaks_find(&p, n);
    CHECK(p.n >= 5 && p.n <= 12 && fabsf(p.at[0].x - 24) <= 1.5f && fabsf(p.at[0].y - 24) <= 1.5f);
    float sx = 0, sy = 0;
    for (int i = 1; i < p.n; i++) { CHECK(cell(n, p.at[i].x, p.at[i].y) && hypotf(p.at[i].x - 24, p.at[i].y - 24) > 10); sx += p.at[i].x - 24; sy += p.at[i].y - 24; }
    CHECK(fabsf(sx / (float)p.n) < 6 && fabsf(sy / (float)p.n) < 6);         /* on all sides */
    /* until one is moved, it is the same one */
    Nib *same = peaks_nib(&p);
    CHECK(same == n);
    nib_free(same);
    /* down in the middle: it is so there, the ends stay, and all of it goes on painting */
    peaks_set(&p, 0, 0);
    Nib *o = peaks_nib(&p);
    CHECK(cell(o, p.at[0].x, p.at[0].y) <= 6 && o->reach == n->reach);
    for (int i = 1; i < p.n; i++) CHECK(abs(cell(o, p.at[i].x, p.at[i].y) - cell(n, p.at[i].x, p.at[i].y)) <= 3);
    for (int i = 0; i < 48 * 48; i++) CHECK(!o->at[i] == !n->at[i]);
    /* and back up: nothing was lost on the way */
    peaks_set(&p, 0, 1);
    Nib *back = peaks_nib(&p);
    CHECK(nib_same(back, n));
    nib_free(back);
    peaks_set(&p, 0, .5f);
    int k = peaks_add(&p, 24, 12);
    float v = peaks_value(&p, k);
    CHECK(k == p.n - 1 && v > .5f && v < 1 && peaks_add(&p, 0, 0) == -1);
    peaks_drop(&p, k);
    CHECK(peaks_value(&p, 0) == .5f);
    /* over what it became, the same points; not over another silhouette */
    int many = p.n;
    CHECK(peaks_move(&p, o) && p.n == many && peaks_value(&p, 0) < .03f);
    Nib *star = nib_shape(NIB_STAR, 48, 48);
    CHECK(!peaks_move(&p, star));
    /* its five points have one each */
    peaks_find(&p, star);
    for (int i = 0; i < 5; i++) {
        float a = 2 * IRO_PI * (float)i / 5, least = 99;
        for (int j = 0; j < p.n; j++) least = fmin2(least, hypotf(p.at[j].x - 24 - sinf(a) * 24, p.at[j].y - 24 + cosf(a) * 24));
        CHECK(least < 7);
    }
    nib_free(star);
    nib_free(o);
    nib_free(n);

    /* a gradient does not become a few steps when one point is moved */
    n = nib_new(64, 16);
    for (int i = 0; i < 64 * 16; i++) n->at[i] = (u8)(20 + i % 64 * 3);
    nib_settle(n);
    peaks_find(&p, n);
    peaks_set(&p, 0, peaks_value(&p, 0) + .1f);
    o = peaks_nib(&p);
    int worst = 0;
    for (int x = 1; x < 64; x++) worst = imax(worst, abs(o->at[8 * 64 + x] - o->at[8 * 64 + x - 1] - 3));
    CHECK(worst <= 4);
    nib_free(o);
    nib_free(n);

    /* each piece has its own */
    n = nib_new(40, 12);
    nib_draw(n, NIB_OVAL, 0, 0, 11, 11, 255, true, 0);
    nib_draw(n, NIB_BOX, 30, 4, 33, 7, 255, true, 0);
    peaks_find(&p, n);
    CHECK(p.n >= 2 && p.at[0].x < 12 && p.at[1].x > 30 && p.at[1].x < 34);
    nib_free(n);
    n = nib_new(8, 8);
    peaks_find(&p, n);
    CHECK(p.n == 0);
    nib_free(n);

    n = nib_shape(0, 256, 256);
    double t = clock_now();
    peaks_find(&p, n);
    double found = clock_now() - t;
    peaks_set(&p, 0, .2f);
    t = clock_now();
    o = peaks_nib(&p);
    printf("peaks    256 x 256: %.1f ms to find %d, %.1f ms to move one\n", found * 1000, p.n, (clock_now() - t) * 1000);
    nib_free(o);
    nib_free(n);
    peaks_free(&p);
}

/* The silhouette is drawn without a thought for how much each point paints. */
static void sketched(void)
{
    Nib *n = nib_new(6, 1);
    n->at[1] = 90;
    n->at[2] = 200;
    nib_settle(n);
    nib_sketch(n, NIB_LINE, 0, 0, 4, 0, true, true, 0);
    CHECK(n->at[0] == 255 && n->at[1] == 90 && n->at[2] == 200 && n->at[4] == 255 && !n->at[5] && fabsf(n->cx - 2.5f) < 1e-6f);
    nib_sketch(n, NIB_FILL, 3, 0, 3, 0, false, true, 0);
    CHECK(n->reach == 0 && !n->at[1] && !n->at[4]);       /* all of what is joined, whatever it paints */
    nib_free(n);
}

static void dome(const void *of, float x, float y, float o[4]) { (void)of; o[0] = o[1] = o[2] = o[3] = fmax2(0, .8f - x * x - y * y); }

static void turned(void)
{
    const Ground g = { 200, 150, 100 };
    for (int yaw = -180; yaw < 180; yaw += 45) for (int pitch = 30; pitch <= 85; pitch += 11) {
        Relief v = { (float)yaw, (float)pitch, false, 0, 0 };
        for (int i = 0; i < 9; i++) {
            float x = (float)(i % 3 - 1) * .4f, y = (float)(i / 3 - 1) * .4f, h[4], sx, sy, px, py, tx, ty;
            dome(NULL, x, y, h);
            relief_put(&v, &g, x, y, h[3], &sx, &sy);
            bool hit = relief_pick(&v, &g, dome, NULL, sx, sy, &px, &py);
            CHECK(hit);
            if (!hit) continue;
            dome(NULL, px, py, h);
            relief_put(&v, &g, px, py, h[3], &tx, &ty);
            CHECK(hypotf(tx - sx, ty - sy) < 2);           /* it is seen in the same place, though something may be before it */
            if (pitch > 60) CHECK(hypotf(px - x, py - y) < .05f);
        }
        float x, y;
        CHECK(!relief_pick(&v, &g, dome, NULL, 320, 150, &x, &y) && !relief_pick(&v, &g, dome, NULL, 200, 290, &x, &y));
    }
}

int main(void)
{
    jobs_start(nothing);
    scattered();
    points();
    sketched();
    turned();
    jobs_stop();
    return REPORT("peaks");
}
