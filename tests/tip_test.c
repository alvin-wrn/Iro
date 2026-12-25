/* The tip of a brush: its curve, and what is painted with it. */
#include "core/str.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "jobs/jobs.h"
#include "test.h"

static void changed(bool s) { (void)s; }
static void refused(const char *why) { (void)why; }

static void curves(void)
{
    float v[TIP_TABLE + 1];
    for (int s = 0; s < TIP_SHAPES; s++) {
        BrushTip t = tip_like((TipShape)s);
        tip_table(&t, v);
        CHECK(tip_which(&t) == s && t.n >= 2 && t.at[0][0] == 0 && t.at[t.n - 1][0] == 1);
        CHECK(fabsf(v[0] - t.at[0][1]) < 1e-4f && fabsf(v[TIP_TABLE] - t.at[t.n - 1][1]) < 1e-4f);
        /* between two points it never leaves them */
        bool in = true;
        for (int k = 0, i = 0; k <= TIP_TABLE; k++) {
            float x = (float)k / TIP_TABLE;
            while (i + 2 < t.n && x > t.at[i + 1][0]) i++;
            in &= v[k] >= fmin2(t.at[i][1], t.at[i + 1][1]) - 1e-4f && v[k] <= fmax2(t.at[i][1], t.at[i + 1][1]) + 1e-4f;
        }
        CHECK(in);
    }
    BrushTip t = tip_like(TIP_SOFT);
    CHECK(tip_add(&t, .5f, .9f) == 1 && t.n == 3 && tip_which(&t) == -1);
    CHECK(tip_add(&t, .5f, .2f) == -1 && tip_add(&t, 0, 1) == -1 && tip_add(&t, 2, 1) == -1);
    tip_move(&t, 1, 5, -3);
    CHECK(t.at[1][0] < 1 && t.at[1][1] == 0);
    tip_move(&t, 0, .4f, .5f);
    CHECK(t.at[0][0] == 0 && t.at[0][1] == .5f);
    tip_remove(&t, 0);
    tip_remove(&t, 2);
    CHECK(t.n == 3);
    tip_remove(&t, 1);
    CHECK(t.n == 2);
    for (int i = 1; i < 60; i++) tip_add(&t, (float)i / 60, .5f);
    CHECK(t.n == TIP_POINTS);
    tip_table(&t, v);
    CHECK(isfinite(v[77]));
}

static u32 at(int x, int y)
{
    paint_wait();
    jobs_drain_ui();
    const Block *b = store_get(canvas_layer(project_canvas())->store, x / TILE, y / TILE);
    return b ? b->px[(y % TILE) * TILE + x % TILE] >> 24 : 0;
}

/* One touch in the middle, with that tip. */
static void dab(TipShape s)
{
    Brush b = { .color = 0xFF000000, .size = 100, .opacity = 1, .flow = 1, .spacing = .1f, .tip = tip_like(s) };
    paint_begin(&b);
    paint_to(128, 128);
    paint_end();
}

int main(void)
{
    curves();
    jobs_start(NULL);
    paint_start(&(PaintEvents){ changed, refused });
    Project *p = project_new("Tip", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("Canvas", 256, 256, 0, "Layer"), 0);
    paint_open(p);
    dab(TIP_RING);
    CHECK(at(128, 128) < 3 && at(128 + 39, 128) > 245 && at(128, 128 - 39) > 245 && at(128 + 52, 128) == 0);
    paint_undo();
    CHECK(at(128 + 39, 128) == 0);
    dab(TIP_SOFT);
    CHECK(at(128, 128) > 250 && abs((int)at(128 + 25, 128) - 128) < 8 && at(128 + 48, 128) < 8);
    paint_undo();
    dab(TIP_HARD);
    CHECK(at(128 + 46, 128) > 250 && at(128 + 51, 128) == 0);
    paint_stop();
    jobs_stop();
    return REPORT("tip");
}
