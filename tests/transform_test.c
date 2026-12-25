/* Turning a picture loses nothing, and the lines for composing are where they say. */
#include "canvas/grid.h"
#include "doc/edit.h"
#include "doc/transform.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "test.h"

static void nothing(void) { }

static u32 at(const Store *s, int x, int y)
{
    int tx = (int)floor((double)x / TILE), ty = (int)floor((double)y / TILE);
    const Block *b = store_get(s, tx, ty);
    return b ? b->px[(y - ty * TILE) * TILE + x - tx * TILE] : 0;
}

static u32 value(int x, int y) { return 0xFF000000 | (u32)(x & 4095) << 12 | (u32)(y & 4095); }

static Canvas *painted(int w, int h)
{
    Canvas *c = canvas_make("a", w, h, 0, "l");
    Store *s = c->layer.v[0].store;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            Block **b = &s->at[store_index(s, x / TILE, y / TILE)];
            if (!*b) *b = block_new();
            (*b)->px[y % TILE * TILE + x % TILE] = value(x, y);
        }
    return c;
}

static Project *step(Project *p, Edit e)
{
    bool undo;
    const char *why = NULL;
    Project *n = edit_apply(p, &e, NULL, &undo, &why);
    CHECK(n != NULL);
    if (!n) return p;
    project_free(p);
    return n;
}

static bool same(const Project *p, int w, int h)
{
    const Canvas *c = p->canvas.v[0];
    if (c->w != w || c->h != h) return false;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (at(c->layer.v[0].store, x, y) != value(x, y)) return false;
    return true;
}

static void turns(void)
{
    const int w = 700, h = 331;
    Project *p = project_new("t", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, painted(w, h), 0);
    p = step(p, (Edit){ .kind = EDIT_GUIDE_ADD, .b = 1, .v = 100 });
    p = step(p, (Edit){ .kind = EDIT_CANVAS_TURN, .a = TURN_RIGHT });
    const Canvas *c = p->canvas.v[0];
    CHECK(c->w == h && c->h == w && at(c->layer.v[0].store, h - 1, 0) == value(0, 0) && at(c->layer.v[0].store, 0, 0) == value(0, h - 1));
    CHECK(!c->guide.v[0].angle && c->guide.v[0].y == 100);
    for (int i = 0; i < 3; i++) p = step(p, (Edit){ .kind = EDIT_CANVAS_TURN, .a = TURN_RIGHT });
    CHECK(same(p, w, h) && p->canvas.v[0]->guide.v[0].angle == 90 && p->canvas.v[0]->guide.v[0].x == 100);
    static const Turn pairs[][2] = { { TURN_FLIP_H, TURN_FLIP_H }, { TURN_FLIP_V, TURN_FLIP_V }, { TURN_HALF, TURN_HALF }, { TURN_LEFT, TURN_RIGHT } };
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < COUNT(pairs); i++) {
            for (int j = 0; j < 2; j++) p = step(p, (Edit){ .kind = k ? EDIT_LAYER_TURN : EDIT_CANVAS_TURN, .a = pairs[i][j] });
            int box[4];
            const Store *s = p->canvas.v[0]->layer.v[0].store;
            CHECK(store_bounds(s, box) && box[2] - box[0] == w && box[3] - box[1] == h);
            /* around the middle of an odd box there is no exact place: one pixel at most */
            CHECK(abs(box[0]) <= 1 && abs(box[1]) <= 1 && at(s, box[0], box[1]) == value(0, 0) && at(s, box[2] - 1, box[3] - 1) == value(w - 1, h - 1));
            if (!k) CHECK(same(p, w, h));
            if (k && (box[0] || box[1])) p = step(p, (Edit){ .kind = EDIT_LAYER_SHIFT, .a = -box[0], .b = -box[1] });
        }
    p = step(p, (Edit){ .kind = EDIT_LAYER_SCALE, .b = 1, .m = { 0, .5, .5 } });
    int box[4];
    CHECK(store_bounds(p->canvas.v[0]->layer.v[0].store, box) && abs(box[2] - box[0] - w / 2) <= 2 && abs(box[3] - box[1] - h / 2) <= 2);
    p = step(p, (Edit){ .kind = EDIT_LAYER_SCALE, .b = 1, .m = { 45, 1, 1 } });
    CHECK(store_bounds(p->canvas.v[0]->layer.v[0].store, box) && abs(box[2] - box[0] - (int)((w + h) / 2 * .70711)) <= 4);
    u32 mid = at(p->canvas.v[0]->layer.v[0].store, (box[0] + box[2]) / 2, (box[1] + box[3]) / 2);
    CHECK(mid >> 24 == 255);
    project_free(p);
}

/* In perspective: each pixel is that of the place it comes from, masks go along, and coming back gives the same. */
static void bent(void)
{
    const int w = 900, h = 700, box[4] = { 0, 0, w, h };
    double to[4][2] = { { 100, 50 }, { 700, 150 }, { 40, 600 }, { 850, 690 } }, u, v;
    Affine a, back;
    CHECK(affine_corners(box, to, &a) && affine_invert(&a, &back));
    Canvas *c = canvas_make("a", w, h, 0, "l");
    Store *s = c->layer.v[0].store;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        Block **b = &s->at[store_index(s, x / TILE, y / TILE)];
        if (!*b) *b = block_new();
        (*b)->px[y % TILE * TILE + x % TILE] = 0xFF000000 | (u32)(x * 255 / w) << 16 | (u32)(y * 255 / h) << 8;
    }
    Project *p = project_new("t", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, c, 0);
    Edit e = { .kind = EDIT_LAYER_SCALE, .b = 1, .c = 1 };
    memcpy(e.m, a.m, sizeof e.m);
    p = step(p, e);
    const Store *n = p->canvas.v[0]->layer.v[0].store;
    int far_ = 0, seen = 0, is[4];
    CHECK(store_bounds(n, is) && abs(is[0] - 40) <= 1 && abs(is[1] - 50) <= 1 && abs(is[2] - 850) <= 1 && abs(is[3] - 690) <= 1);
    for (int y = 0; y < h; y += 7) for (int x = 0; x < w; x += 7) {
        bool in_ = affine_at(back.m, x + .5, y + .5, &u, &v) && u > 3 && v > 3 && u < w - 3 && v < h - 3;
        bool out = !affine_at(back.m, x + .5, y + .5, &u, &v) || u < -3 || v < -3 || u > w + 3 || v > h + 3;
        u32 px = at(n, x, y);
        if (out) { CHECK(!px); continue; }
        if (!in_) continue;
        seen++;
        far_ = imax(far_, px >> 24 != 255 ? 999 : 0);
        far_ = imax(far_, imax(abs((int)(px >> 16 & 255) - (int)(u * 255 / w)), abs((int)(px >> 8 & 255) - (int)(v * 255 / h))));
    }
    CHECK(seen > 4000 && far_ <= 2);
    memcpy(e.m, back.m, sizeof e.m);
    p = step(p, e);
    CHECK(store_bounds(p->canvas.v[0]->layer.v[0].store, is) && abs(is[0]) <= 4 && abs(is[1]) <= 4 && abs(is[2] - w) <= 4 && abs(is[3] - h) <= 4);     /* soft edges */

    project_free(p);
}

static void spiral(void)
{
    float xy[9 * 14 + 1][2], cut[SPIRAL_TURNS][4];
    for (int turn = 0; turn < 4; turn++) {
        grid_spiral(turn, COUNT(xy), xy, cut);
        float jump = 0;
        for (int i = 0; i < COUNT(xy); i++) {
            CHECK(xy[i][0] >= -.001f && xy[i][0] <= 1.001f && xy[i][1] >= -.001f && xy[i][1] <= 1.001f);
            if (i) jump = fmax2(jump, hypotf((xy[i][0] - xy[i - 1][0]) * 1.618f, xy[i][1] - xy[i - 1][1]));
        }
        CHECK(jump < .13f);                          /* it never jumps */
        /* it ends at the place each four quarters come closer to: 1 / (1 - 1 / PHI^4), of PHI */
        float x = turn & 1 ? 1 - xy[COUNT(xy) - 1][0] : xy[COUNT(xy) - 1][0], y = turn & 2 ? 1 - xy[COUNT(xy) - 1][1] : xy[COUNT(xy) - 1][1];
        CHECK(fabsf(x - .7236f) < .02f && fabsf(y - .7236f) < .03f);
        /* each square is taken where its quarter ends, and is 1 / PHI of the one before */
        for (int q = 0; q < SPIRAL_TURNS; q++) {
            const float *end = xy[(q + 1) * 14], *l = cut[q];
            CHECK(q % 2 ? fabsf(l[1] - l[3]) < 1e-5f && fabsf(end[1] - l[1]) < 1e-4f : fabsf(l[0] - l[2]) < 1e-5f && fabsf(end[0] - l[0]) < 1e-4f);
            float r = hypotf((end[0] - xy[q * 14][0]) * GOLDEN, end[1] - xy[q * 14][1]) / sqrtf(2);
            CHECK(fabsf(r - powf(GOLDEN, (float)-q)) < 1e-3f);
        }
    }
    /* whatever the page, the rectangle is golden, inside of it, and as large as it can be */
    static const float page[][2] = { { 2000, 2000 }, { 1920, 1080 }, { 1080, 1920 }, { 3000, 500 }, { 1618.034f, 1000 }, { 100, 170 } };
    for (int i = 0; i < COUNT(page); i++) {
        Rect g = grid_golden(page[i][0], page[i][1]);
        float w = rect_w(g), h = rect_h(g);
        CHECK(fabsf(fmax2(w, h) / fmin2(w, h) - GOLDEN) < 1e-4f);
        CHECK(g.x0 >= -.01f && g.y0 >= -.01f && g.x1 <= page[i][0] + .01f && g.y1 <= page[i][1] + .01f);
        CHECK(fabsf(w - page[i][0]) < .1f || fabsf(h - page[i][1]) < .1f);
    }}

int main(void)
{
    jobs_start(nothing);
    turns();
    bent();
    spiral();
    Canvas *c = painted(4000, 3000);
    Affine a = affine_about(2000, 1500, 30, 1, 1);
    double t = clock_now();
    Store *s = store_affine(c->layer.v[0].store, &a, true, c->tw, c->th);
    printf("transform 12 Mpx turned 30 degrees, smooth: %.0f ms\n", (clock_now() - t) * 1000);
    store_free(s);
    canvas_free(c);
    jobs_stop();
    return REPORT("transform");
}