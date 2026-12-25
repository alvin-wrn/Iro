/* Selecting, painting inside of it, moving it, and masks. */
#include "core/str.h"
#include "doc/compose.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "doc/part.h"
#include "doc/transform.h"
#include "files/project_file.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "platform/fs.h"
#include "test.h"

#define W 700
#define H 500

static void nothing(void) { }
static void changed(bool structure) { (void)structure; }
static const char *why_not;
static void refused(const char *why) { why_not = why; }
static const Canvas *now(void) { paint_wait(); jobs_drain_ui(); return project_canvas(); }
static const Layer *top(void) { return canvas_layer(now()); }
static u32 pixel(const Store *s, int x, int y) { const Block *b = store_get(s, x >> 8, y >> 8); return b ? b->px[(y & 255) * TILE + (x & 255)] : 0; }
static u32 seen(int x, int y) { u32 c = 0; return compose_pick(now(), x, y, &c) ? c : 1; }
static int in_(int x, int y) { const Canvas *c = now(); return c->selected ? cover_at(c->selected, x, y) : -1; }

static void start(void)
{
    Project *p = project_new("s", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("c", W, H, 0, "a"), 0);
    paint_open(p);
}

static void box(SelectWay way, double x0, double y0, double x1, double y1, double feather)
{
    edit_select((Selection){ .kind = SELECT_RECT, .way = way, .box = { x0, y0, x1, y1 }, .feather = feather }, 0);
}
static void what(SelectKind k, double by) { edit_select((Selection){ .kind = k, .by = by }, 0); }

static void flood(u32 *px, int stride, int x, int y, int w, int h, void *user)
{
    (void)x; (void)y;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) px[j * stride + i] = *(u32 *)user;
}
static u32 red = 0xFFFF0000, blue = 0xFF0000FF, white = 0xFFFFFFFF;

static void shapes(void)
{
    start();
    box(WAY_NEW, 100, 90, 300, 280, 0);
    CHECK(in_(100, 90) == 255 && in_(299, 279) == 255 && !in_(99, 90) && !in_(300, 279) && !in_(100, 89) && !in_(299, 280));
    box(WAY_ADD, 290, 100, 400, 200, 0);
    CHECK(in_(350, 150) == 255 && in_(295, 150) == 255 && !in_(350, 250));
    box(WAY_TAKE, 120, 100, 140, 120, 0);
    CHECK(!in_(130, 110) && in_(110, 110) == 255);
    box(WAY_CROSS, 0, 0, 200, 150, 0);
    CHECK(in_(110, 95) == 255 && !in_(250, 95) && !in_(110, 200));
    paint_undo();
    CHECK(in_(250, 95) == 255);
    what(SELECT_INVERT, 0);
    CHECK(!in_(250, 95) && in_(0, 0) == 255 && in_(W - 1, H - 1) == 255 && !in_(W, 0) && !in_(0, H) && in_(130, 110) == 255);
    what(SELECT_NONE, 0);
    CHECK(in_(0, 0) == -1);
    what(SELECT_ALL, 0);
    CHECK(in_(W - 1, H - 1) == 255 && !in_(W, H - 1));
    box(WAY_NEW, 800, 10, 900, 20, 0);          /* out of the canvas: nothing */
    CHECK(in_(0, 0) == -1);
    /* a circle covers what it has to */
    edit_select((Selection){ .kind = SELECT_ELLIPSE, .box = { 200, 100, 500, 400 } }, 0);
    double sum = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) sum += in_(x, y) / 255.;
    CHECK(fabs(sum - 3.14159265 * 150 * 150) < 60);
    /* a triangle, by its points */
    Selection s = { .kind = SELECT_LASSO };
    vec_push(&s.pt, ((Pt){ 100, 100 }));
    vec_push(&s.pt, ((Pt){ 300, 100 }));
    vec_push(&s.pt, ((Pt){ 100, 300 }));
    edit_select(s, 0);
    CHECK(in_(110, 110) == 255 && in_(110, 280) == 255 && !in_(290, 290) && abs(in_(200, 199) - 128) < 3 && !in_(202, 201));
}

static void edges(void)
{
    start();
    box(WAY_NEW, 200, 150, 400, 350, 0);
    what(SELECT_GROW, 10);
    CHECK(in_(191, 250) == 255 && !in_(188, 250) && in_(300, 141) == 255 && !in_(300, 138) && !in_(191, 141));       /* round corners */
    what(SELECT_GROW, -10);
    CHECK(in_(201, 250) == 255 && !in_(198, 250));
    what(SELECT_GROW, -150);
    CHECK(in_(300, 250) == -1);
    box(WAY_NEW, 0, 0, W, 200, 0);              /* against the edge of the canvas it does not come in */
    what(SELECT_GROW, -20);
    CHECK(in_(0, 0) == 255 && in_(W - 1, 100) == 255 && in_(300, 178) == 255 && !in_(300, 182));
    box(WAY_NEW, 200, 150, 400, 350, 0);
    what(SELECT_FEATHER, 8);
    int half = in_(200, 250) + in_(199, 250);
    CHECK(abs(half - 255) < 4 && in_(300, 250) == 255 && in_(190, 250) > 10 && in_(190, 250) < 50);
    box(WAY_NEW, 0, 100, 300, 300, 8);
    CHECK(in_(0, 200) == 255 && abs(in_(300, 200) + in_(299, 200) - 255) < 4);
}

static void colours(void)
{
    start();
    box(WAY_NEW, 100, 100, 200, 200, 0);
    paint_filter(flood, &red);
    CHECK(pixel(top()->store, 150, 150) == red && !pixel(top()->store, 99, 150) && !pixel(top()->store, 200, 150));
    box(WAY_NEW, 300, 100, 400, 200, 0);
    paint_filter(flood, &red);
    what(SELECT_NONE, 0);
    edit_select((Selection){ .kind = SELECT_WAND, .box = { 150, 150 }, .by = 20, .touching = true }, 0);
    CHECK(in_(100, 100) == 255 && in_(199, 199) == 255 && !in_(350, 150) && !in_(210, 150));
    edit_select((Selection){ .kind = SELECT_WAND, .box = { 150, 150 }, .by = 20 }, 0);
    CHECK(in_(100, 100) == 255 && in_(350, 150) == 255 && !in_(250, 150));
    edit_select((Selection){ .kind = SELECT_WAND, .box = { 10, 10 }, .by = 20, .touching = true, .all = true }, 0);
    CHECK(in_(0, 0) == 255 && !in_(150, 150) && in_(250, 150) == 255 && in_(W - 1, H - 1) == 255);
    what(SELECT_LAYER, 0);
    CHECK(in_(100, 100) == 255 && in_(350, 150) == 255 && !in_(250, 150));
}

static void inside(void)
{
    start();
    box(WAY_NEW, 100, 100, 300, 300, 0);
    paint_begin(&(Brush){ .color = red, .size = 60, .hardness = 1, .opacity = 1, .flow = 1, .spacing = .1f });
    paint_to(50, 200);
    paint_to(600, 200);
    paint_end();
    CHECK(!pixel(top()->store, 90, 200) && pixel(top()->store, 100, 200) == red && pixel(top()->store, 299, 200) == red && !pixel(top()->store, 300, 200) && !pixel(top()->store, 550, 200));
    /* it moves what is selected, and only that */
    box(WAY_NEW, 100, 100, 200, 300, 0);
    for (int i = 1; i <= 3; i++) edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .a = 40 * i, .b = 100 * i / 3, .gesture = 77 });
    CHECK(!pixel(top()->store, 150, 200) && pixel(top()->store, 250, 200) == red && pixel(top()->store, 230, 300) == red && in_(230, 300) == 255 && !in_(150, 210));
    paint_undo();
    CHECK(pixel(top()->store, 150, 200) == red && !pixel(top()->store, 230, 300) && in_(150, 210) == 255);
    edit_do((Edit){ .kind = EDIT_LAYER_COPY, .text = "+" });
    CHECK(now()->layer.n == 2 && pixel(top()->store, 150, 200) == red && !pixel(top()->store, 250, 200));
    edit_do((Edit){ .kind = EDIT_LAYER_DELETE });
    edit_do((Edit){ .kind = EDIT_LAYER_CLEAR });
    CHECK(!pixel(top()->store, 150, 200) && pixel(top()->store, 250, 200) == red);
    paint_undo();
    /* half of it, turned around its own middle: that of what is selected */
    edit_do((Edit){ .kind = EDIT_LAYER_TURN, .a = TURN_RIGHT });
    CHECK(pixel(top()->store, 150, 160) == red && !pixel(top()->store, 105, 200) && pixel(top()->store, 250, 200) == red);
    paint_undo();
    /* the canvas grows, and what is selected stays where it was */
    edit_do((Edit){ .kind = EDIT_CANVAS_SIZE, .a = W + 300, .b = H, .c = 300 });
    CHECK(in_(400, 100) == 255 && !in_(399, 100) && !in_(500, 150) && cover_at(now()->selected, 999, 10) == 0);
    edit_do((Edit){ .kind = EDIT_CANVAS_TURN, .a = TURN_FLIP_H });
    CHECK(in_(W + 299 - 400, 100) == 255 && !in_(W + 299 - 399, 100));
}

static void stroke(u32 color, bool erase, float x)
{
    paint_begin(&(Brush){ .color = color, .size = 40, .hardness = 1, .opacity = 1, .flow = 1, .spacing = .1f, .erase = erase });
    paint_to(x, 100);
    paint_to(x, 300);
    paint_end();
}

static void masks(void)
{
    char path[600];
    start();
    paint_filter(flood, &red);
    box(WAY_NEW, 100, 100, 400, 400, 0);
    edit_do((Edit){ .kind = EDIT_LAYER_MASK, .a = 1 });
    what(SELECT_NONE, 0);
    CHECK(top()->mask && top()->on_mask && seen(200, 200) == red && seen(50, 50) == 0);
    stroke(0xFF000000, false, 200);
    CHECK(seen(200, 200) == 0 && seen(240, 200) == red && pixel(top()->store, 200, 200) == red);
    stroke(0xFFFFFFFF, false, 50);
    CHECK(seen(50, 200) == red && seen(50, 50) == 0);
    stroke(0xFF808080, false, 300);
    CHECK(abs((int)(seen(300, 200) >> 24) - 128) <= 1);
    stroke(0xFFFFFFFF, true, 350);
    CHECK(seen(350, 200) == 0);
    paint_undo();
    CHECK(seen(350, 200) == red && seen(50, 200) == red);
    paint_redo();
    CHECK(seen(350, 200) == 0);
    /* on the pixels again */
    edit_do((Edit){ .kind = EDIT_LAYER_ON_MASK, .a = 0 });
    stroke(blue, false, 240);
    CHECK(seen(240, 200) == blue && seen(200, 200) == 0);
    edit_do((Edit){ .kind = EDIT_LAYER_MASK_OFF, .a = 1 });
    CHECK(seen(200, 200) == red && seen(600, 50) == red);
    edit_do((Edit){ .kind = EDIT_LAYER_MASK_OFF, .a = 0 });
    edit_do((Edit){ .kind = EDIT_LAYER_MASK, .a = 3 });
    CHECK(seen(200, 200) == red && seen(600, 50) == red && seen(380, 120) == 0);
    paint_undo();
    /* it moves with the layer */
    edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .a = 30, .b = 10 });
    CHECK(seen(230, 210) == 0 && seen(270, 210) == blue && seen(50, 210) == 0 && seen(80, 210) == red);
    /* what is saved comes back */
    GetTempPathA(MAX_PATH, path);
    snprintf(path + strlen(path), 40, "iro_select_%lu.iro", GetCurrentProcessId());
    int missing;
    paint_wait();
    CHECK(project_save(project_current(), path, &missing));
    const char *why;
    Project *back = project_load(path, &why);
    CHECK(back != NULL);
    int bad_ = 0;
    if (back) {
        const Cover *a = top()->mask, *b = back->canvas.v[0]->layer.v[0].mask;
        for (int y = -20; b && y < H + 20; y++) for (int x = -20; x < W + 20; x++) bad_ += cover_at(a, x, y) != cover_at(b, x, y);
        CHECK(b && !bad_);
        project_free(back);
    }
    fs_remove(path);
    u32 before[4] = { seen(230, 210), seen(270, 210), seen(80, 210), seen(330, 200) };
    edit_do((Edit){ .kind = EDIT_LAYER_MASK_BAKE });
    CHECK(!top()->mask && seen(230, 210) == before[0] && seen(270, 210) == before[1] && seen(80, 210) == before[2] && seen(330, 200) == before[3]);
    paint_undo();
    /* joined with the one below, what is seen stays the same */
    edit_do((Edit){ .kind = EDIT_LAYER_ADD, .text = "b" });
    box(WAY_NEW, 0, 0, 300, 300, 0);
    paint_filter(flood, &white);
    edit_do((Edit){ .kind = EDIT_LAYER_MASK, .a = 2 });
    box(WAY_NEW, 0, 0, 100, 100, 0);
    edit_do((Edit){ .kind = EDIT_LAYER_MASK, .a = 1 });
    u32 was[3] = { seen(50, 50), seen(230, 210), seen(80, 210) };
    CHECK(was[0] == white);
    edit_do((Edit){ .kind = EDIT_LAYER_MERGE });
    CHECK(now()->layer.n == 1 && !top()->mask && seen(50, 50) == was[0] && seen(230, 210) == was[1] && seen(80, 210) == was[2]);
}

/* How wide what is painted is there. */
static int wide(int x)
{
    int n = 0;
    for (int y = 0; y < H; y++) n += pixel(top()->store, x, y) >> 24 > 127;
    return n;
}

static void pressure(void)
{
    start();
    Brush b = { .color = red, .size = 80, .hardness = 1, .opacity = 1, .flow = 1, .spacing = .05f, .by_size = true };
    paint_begin(&b);
    paint_pressed(100, 250, .25f);
    paint_pressed(300, 250, .25f);
    paint_pressed(500, 250, 1);
    paint_pressed(600, 250, 1);
    paint_end();
    CHECK(abs(wide(200) - 20) <= 1 && abs(wide(400) - 50) <= 2 && abs(wide(560) - 80) <= 1);
    paint_undo();
    /* in how many pieces it comes makes no difference */
    b.flow = .3f;
    b.by_flow = true;
    u32 one[7], many[7];
    paint_begin(&b);
    paint_pressed(100, 250, .5f);
    paint_pressed(600, 250, .5f);
    paint_end();
    CHECK(abs(wide(300) - 40) <= 2);
    for (int i = 0; i < 7; i++) one[i] = pixel(top()->store, 150 + i * 60, 250);
    paint_undo();
    paint_begin(&b);
    for (int x = 100; x <= 600; x++) paint_pressed((float)x, 250, .5f);
    paint_end();
    int most = 0;
    for (int i = 0; i < 7; i++) { many[i] = pixel(top()->store, 150 + i * 60, 250); most = imax(most, abs((int)(one[i] >> 24) - (int)(many[i] >> 24))); }
    CHECK(most <= 2);
}

static void speed(void)
{
    Canvas *c = canvas_make("big", 4096, 3072, 0, "a");
    double t = clock_now();
    Cover *a = select_make(c, NULL, &(Selection){ .kind = SELECT_ELLIPSE, .box = { 100, 100, 4000, 3000 } });
    double t1 = clock_now();
    Cover *b = select_make(c, a, &(Selection){ .kind = SELECT_FEATHER, .by = 20 });
    double t2 = clock_now();
    Cover *d = select_make(c, NULL, &(Selection){ .kind = SELECT_WAND, .box = { 5, 5 }, .by = 10, .touching = true });
    double t3 = clock_now();
    printf("select   12.6 Mpx: ellipse %.0f ms, feather %.0f ms, wand %.0f ms\n", (t1 - t) * 1e3, (t2 - t1) * 1e3, (t3 - t2) * 1e3);
    CHECK(a && b && d);
    cover_free(a);
    cover_free(b);
    cover_free(d);
    canvas_free(c);
}

int main(void)
{
    jobs_start(nothing);
    paint_start(&(PaintEvents){ changed, refused });
    shapes();
    edges();
    colours();
    inside();
    masks();
    pressure();
    speed();
    paint_open(NULL);
    paint_wait();
    jobs_drain_ui();
    paint_stop();
    jobs_stop();
    return REPORT("select");
}
