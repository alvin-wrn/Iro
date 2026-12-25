/* The shape of a brush made from a layer: as many points as its silhouette needs, each one as
   opaque as the layer is there. */
#include "doc/cover.h"
#include "doc/select.h"
#include "doc/shade.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "test.h"

static void nothing(void) { }

typedef float (*Drawing)(float x, float y);      /* of 1, over a box from -1 to 1 */
static float disc(float x, float y) { return fclamp((1 - hypotf(x, y)) * 200, 0, 1); }
static float square(float x, float y) { (void)x; (void)y; return 1; }
static float half(float x, float y) { return disc(x, y) * .5f; }
static float air(float x, float y) { return fmax2(0, 1 - hypotf(x, y)); }
static float side(float x, float y) { (void)y; return (x + 1) / 2; }
static float ring(float x, float y) { return fclamp((.12f - fabsf(hypotf(x, y) - .88f)) * 200, 0, 1); }
static float comb(float x, float y) { return y < -.6f || sinf(x * 40) > 0 ? 1.f : 0.f; }

static Canvas *drawn(Drawing d, int x0, int y0, int w, int h)
{
    Canvas *c = canvas_make("a", 1200, 900, 0, "l");
    Store *s = c->layer.v[0].store;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        u32 a = (u32)(d((2 * (float)x + 1) / (float)w - 1, (2 * (float)y + 1) / (float)h - 1) * 255 + .5f);
        int px = x + x0, py = y + y0;
        Block **b = &s->at[store_index(s, px / TILE, py / TILE)];
        if (!*b) *b = block_new();
        (*b)->px[py % TILE * TILE + px % TILE] = a << 24;
    }
    return c;
}

static double tried(const char *name, Drawing d, int w, int h, int *cols, int *rows, Nib **out)
{
    Canvas *c = drawn(d, 130, 70, w, h);
    Shade s;
    double t = clock_now();
    CHECK(shade_take(c, &c->layer.v[0], 1, &s));
    CHECK(abs(s.box[0] - 130) <= 2 && abs(s.box[1] - 70) <= 2 && abs(s.box[2] - 130 - w) <= 3 && abs(s.box[3] - 70 - h) <= 3);
    shade_points(&s, cols, rows);
    t = clock_now() - t;
    Nib *n = shade_nib(&s, *cols, *rows);
    double apart = shade_apart(&s, n);
    printf("%-8s %3d x %-3d  %.1f %% apart, %.0f ms\n", name, *cols, *rows, apart * 100, t * 1000);
    if (out) *out = n; else nib_free(n);
    shade_free(&s);
    canvas_free(c);
    return apart;
}

int main(void)
{
    int w, h, fine, high;
    Nib *n;
    jobs_start(nothing);
    CHECK(tried("square", square, 400, 200, &w, &h, &n) < .03 && w == 2 * h && w <= 16 && n->at[0] == 255);
    nib_free(n);
    CHECK(tried("disc", disc, 500, 500, &w, &h, &n) < .05 && w == h && w >= 12 && w <= 48);
    CHECK(!n->at[0] && n->at[h / 2 * w + w / 2] == 255);
    nib_free(n);
    CHECK(tried("half", half, 500, 500, &fine, &high, &n) < .05 && fine == w && abs(n->at[high / 2 * fine + fine / 2] - 128) <= 1);
    nib_free(n);
    CHECK(tried("air", air, 600, 600, &w, &h, &n) < .05);
    /* a gradient is each point as opaque as it is there */
    for (int x = 0; x < w; x++) {
        float r = fabsf((2 * (float)x + 1) / (float)w - 1);
        CHECK(fabsf((float)n->at[h / 2 * w + x] / 255 - fmax2(0, 1 - r)) < .1f);
    }
    nib_free(n);
    CHECK(tried("side", side, 300, 100, &w, &h, &n) < .05 && n->at[w - 1] > 230 && n->at[w / 2] > 110 && n->at[w / 2] < 150);
    nib_free(n);
    tried("disc", disc, 500, 500, &w, &h, NULL);
    CHECK(tried("ring", ring, 500, 500, &fine, &high, NULL) < .08 && fine >= w);
    CHECK(tried("comb", comb, 700, 300, &fine, &high, NULL) < .2 && fine > w && fine <= NIB_MOST);
    tried("tiny", disc, 7, 5, &w, &h, NULL);
    CHECK(w <= 7 && h <= 5);
    /* only what is selected of it, and what its mask leaves; nothing when there is nothing */
    Canvas *c = drawn(square, 100, 100, 400, 400);
    Shade s;
    c->selected = select_make(c, NULL, &(Selection){ .kind = SELECT_RECT, .box = { 300, 0, 400, 1000 } });
    CHECK(shade_take(c, &c->layer.v[0], 1, &s) && s.box[0] == 300 && s.box[1] == 100 && s.box[2] == 400 && s.box[3] == 500);
    shade_points(&s, &w, &h);
    n = shade_nib(&s, w, h);
    CHECK(h == 4 * w && fabs(shade_reach(&s, n) - hypot(50, 200)) < 8);
    nib_free(n);
    shade_free(&s);
    /* pixels twice as wide */
    CHECK(shade_take(c, &c->layer.v[0], 2, &s));
    shade_points(&s, &w, &h);
    CHECK(h == 2 * w);
    shade_free(&s);
    cover_free(c->selected);
    c->selected = cover_new(0, 0, c->tw, c->th, false);
    CHECK(!shade_take(c, &c->layer.v[0], 1, &s));
    shade_free(&s);
    canvas_free(c);
    jobs_stop();
    return REPORT("shade");
}
