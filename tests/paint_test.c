/* Paints for real, on the threads it uses in the program. */
#include "doc/compose.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "test.h"

static const char *refused;
static u32 bounds_of;
static int bounds[4];

static void nothing(void) { }
static void changed(bool structure) { (void)structure; }
static void refuse(const char *why) { refused = why; }
static void got_bounds(u32 layer, const int b[4]) { bounds_of = layer; memcpy(bounds, b, sizeof bounds); }
static void settle(void) { paint_wait(); jobs_drain_ui(); }
static void edit_now(Edit e) { edit_do(e); settle(); }

static u32 at(int x, int y)
{
    u32 c = 0;
    CHECK(compose_pick(project_canvas(), x, y, &c));
    return c;
}

/* What the interface shows of a tile, by the way it does it. */
static u32 shown(int x, int y)
{
    const Canvas *c = project_canvas();
    Tile *t = &c->surface->tiles[y / TILE * c->tw + x / TILE];
    t->want = 1;
    paint_show();
    settle();
    CHECK(t->rev == t->made);
    return t->px ? t->px[y % TILE * TILE + x % TILE] : c->paper;
}

static int blocks(void) { return (int)(store_bytes(canvas_layer(project_canvas())->store) / sizeof(Block)); }
static const Layer *layer(int i) { return &project_canvas()->layer.v[i]; }

static void half(u32 *px, int stride, int x, int y, int w, int h, void *user)
{
    (void)x; (void)y; (void)user;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) px[j * stride + i] = 0xFF808080;
}

static const Brush red = { 0xFFFF0000, 40, 1, 1, 1, .1f, false }, half_red = { 0xFFFF0000, 40, 1, .5f, 1, .1f, false };
static const Brush blue = { 0xFF0000FF, 40, 1, 1, 1, .1f, false }, eraser = { 0, 40, 1, 1, 1, .1f, true };

static void line(const Brush *b, float x0, float y0, float x1, float y1)
{
    paint_begin(b);
    paint_to(x0, y0);
    paint_to(x1, y1);
    paint_end();
    settle();
}

static void strokes(void)
{
    CHECK(project_canvas() && project_canvas()->w == 4000);
    CHECK(blocks() == 0);                           /* a new canvas takes no memory */
    CHECK(at(10, 10) == 0xFFFFFFFF);
    line(&red, 100, 100, 900, 100);
    CHECK(at(500, 100) == 0xFFFF0000 && at(500, 200) == 0xFFFFFFFF);
    CHECK(shown(500, 100) == 0xFFFF0000 && shown(500, 200) == 0xFFFFFFFF);
    CHECK(blocks() == 4);                           /* only those it went over */
    CHECK(paint_can_undo() && !paint_can_redo());

    paint_undo();
    settle();
    CHECK(at(500, 100) == 0xFFFFFFFF && shown(500, 100) == 0xFFFFFFFF && !paint_can_undo() && paint_can_redo());
    paint_redo();
    settle();
    CHECK(at(500, 100) == 0xFFFF0000 && shown(500, 100) == 0xFFFF0000);

    /* the opacity is that of the whole stroke, however many times it goes over */
    paint_begin(&half_red);
    paint_to(300, 1000);
    for (int i = 0; i < 6; i++) paint_to(i & 1 ? 300.f : 800.f, 1000);
    paint_end();
    settle();
    u32 c = at(500, 1000);
    CHECK((c >> 16 & 255) == 255 && abs((int)(c & 255) - 128) <= 2);

    line(&eraser, 500, 100, 500, 100);              /* under the layer there is paper */
    CHECK(at(500, 100) == 0xFFFFFFFF && at(800, 100) == 0xFFFF0000);

    /* outside the picture nothing happens, and nothing breaks */
    line(&red, -500, -500, 9000, 9000);
    CHECK(at(1500, 1500) == 0xFFFF0000);

    paint_filter(half, NULL);
    settle();
    CHECK(at(3999, 2999) == 0xFF808080 && at(0, 0) == 0xFF808080);
    paint_undo();
    settle();
    CHECK(at(3999, 2999) == 0xFFFFFFFF);
}

static void layers(void)
{
    edit_now((Edit){ .kind = EDIT_LAYER_ADD, .text = "Layer" });
    CHECK(project_canvas()->layer.n == 2 && project_canvas()->active == 1 && !strcmp(layer(1)->name, "Layer 2"));
    line(&blue, 100, 100, 900, 100);
    CHECK(at(300, 100) == 0xFF0000FF && shown(300, 100) == 0xFF0000FF);
    edit_now((Edit){ .kind = EDIT_LAYER_OPACITY, .a = 50 });
    u32 c = at(300, 100);
    CHECK(abs((int)(c >> 16 & 255) - 127) <= 1 && abs((int)(c & 255) - 128) <= 1 && c == shown(300, 100));
    edit_now((Edit){ .kind = EDIT_LAYER_OPACITY, .a = 100 });
    edit_now((Edit){ .kind = EDIT_LAYER_BLEND, .a = BLEND_MULTIPLY });
    CHECK(at(300, 100) == 0xFF000000);              /* blue by red */
    edit_now((Edit){ .kind = EDIT_LAYER_BLEND, .a = BLEND_SCREEN });
    CHECK(at(300, 100) == 0xFFFF00FF && shown(300, 100) == 0xFFFF00FF);
    edit_now((Edit){ .kind = EDIT_LAYER_HIDDEN, .a = 1 });
    CHECK(at(300, 100) == 0xFFFF0000 && shown(300, 100) == 0xFFFF0000);
    line(&blue, 100, 300, 900, 300);
    CHECK(refused && !strcmp(refused, "layer.is.hidden") && at(300, 300) != 0xFF0000FF);
    paint_undo();
    paint_undo();
    settle();
    CHECK(!layer(1)->hidden && layer(1)->blend == BLEND_MULTIPLY);

    /* one drag of a slider is one step */
    for (int i = 0; i < 20; i++) edit_do((Edit){ .kind = EDIT_LAYER_OPACITY, .a = 10 + i, .gesture = 7 });
    settle();
    CHECK(layer(1)->opacity == 29);
    edit_now((Edit){ .kind = EDIT_LAYER_OPACITY, .a = 40, .gesture = 7 });
    paint_undo();
    settle();
    CHECK(layer(1)->opacity == 100 && layer(1)->blend == BLEND_MULTIPLY);

    edit_now((Edit){ .kind = EDIT_LAYER_LOCKED, .a = 1 });
    refused = NULL;
    line(&red, 100, 800, 500, 800);
    CHECK(refused && at(300, 800) == 0xFFFFFFFF);
    edit_now((Edit){ .kind = EDIT_LAYER_LOCKED, .a = 0 });

    /* a copy shares its pixels until one of them is painted */
    edit_now((Edit){ .kind = EDIT_LAYER_COPY, .text = " copy" });
    CHECK(project_canvas()->layer.n == 3 && layer(2)->store->at[0] == layer(1)->store->at[0] && layer(1)->store->at[0]);
    line(&red, 100, 100, 200, 100);
    CHECK(layer(2)->store->at[0] != layer(1)->store->at[0] && layer(1)->store->at[0]->px[100 * TILE + 150] == 0xFF0000FF);

    /* what is moved out of the canvas comes back whole */
    paint_bounds(got_bounds);
    settle();
    CHECK(bounds_of == layer(2)->id && bounds[0] == 80 && bounds[1] == 80 && bounds[2] == 920 && bounds[3] == 120);
    u32 before = store_get(layer(2)->store, 1, 0)->px[100 * TILE + 100];
    edit_now((Edit){ .kind = EDIT_LAYER_SHIFT, .a = -2000, .b = 37, .gesture = 8 });
    edit_now((Edit){ .kind = EDIT_LAYER_SHIFT, .a = -3000, .b = 11, .gesture = 8 });
    paint_bounds(got_bounds);
    settle();
    CHECK(bounds[0] == 80 - 3000 && bounds[1] == 91 && bounds[2] == 920 - 3000);
    edit_now((Edit){ .kind = EDIT_LAYER_SHIFT, .a = 3000, .b = -11 });
    CHECK(store_get(layer(2)->store, 1, 0)->px[100 * TILE + 100] == before && layer(2)->store->w <= project_canvas()->tw + 1);
    paint_undo();
    paint_undo();
    settle();
    paint_bounds(got_bounds);
    settle();
    CHECK(bounds[0] == 80);

    edit_now((Edit){ .kind = EDIT_LAYER_BLEND, .a = BLEND_NORMAL });
    u32 seen = at(150, 100), other = at(700, 100);
    edit_now((Edit){ .kind = EDIT_LAYER_MERGE });
    CHECK(project_canvas()->layer.n == 2);
    edit_now((Edit){ .kind = EDIT_LAYER_FLATTEN });
    CHECK(project_canvas()->layer.n == 1 && at(1500, 1500) == 0xFFFF0000);
    paint_undo();
    paint_undo();
    settle();
    CHECK(project_canvas()->layer.n == 3 && at(150, 100) == seen && at(700, 100) == other);
    edit_now((Edit){ .kind = EDIT_LAYER_ORDER, .a = 0 });
    CHECK(project_canvas()->active == 0);

    /* painting that does not change what is transparent */
    edit_now((Edit){ .kind = EDIT_LAYER_ADD, .text = "Layer" });
    line(&half_red, 2000, 2500, 2100, 2500);
    edit_now((Edit){ .kind = EDIT_LAYER_KEEP_ALPHA, .a = 1 });
    line(&blue, 2050, 2400, 2050, 2600);
    const Block *b = store_get(canvas_layer(project_canvas())->store, 2050 / TILE, 2500 / TILE);
    CHECK(b && b->px[2500 % TILE * TILE + 2050 % TILE] == 0x80000080 && b->px[2450 % TILE * TILE + 2050 % TILE] == 0);
}

static void canvases(void)
{
    const Project *p = project_current();
    int n = p->canvas.v[0]->layer.n;
    edit_now((Edit){ .kind = EDIT_CANVAS_ADD, .made = canvas_make("Second", 300, 200, 0, "Layer 1") });
    p = project_current();
    CHECK(p->canvas.n == 2 && p->active == 1 && project_canvas()->w == 300);
    CHECK(at(5, 5) == 0);
    line(&red, 50, 50, 60, 50);
    edit_now((Edit){ .kind = EDIT_CANVAS_SIZE, .a = 700, .b = 600, .c = 400, .d = 300 });
    CHECK(project_canvas()->w == 700 && at(455, 350) == 0xFFFF0000 && at(55, 50) == 0);
    edit_now((Edit){ .kind = EDIT_CANVAS_CHOOSE, .canvas = project_current()->canvas.v[0]->id });
    CHECK(project_canvas()->w == 4000 && project_canvas()->layer.n == n);
    paint_undo();
    paint_undo();                                   /* it goes where the change was */
    settle();
    CHECK(project_canvas()->w == 300 && at(55, 50) == 0);
    edit_now((Edit){ .kind = EDIT_GUIDE_ADD, .b = 1, .v = 20 });
    edit_now((Edit){ .kind = EDIT_GUIDE_MOVE, .a = 0, .v = 33.5 });
    CHECK(project_canvas()->guide.n == 1 && project_canvas()->guide.v[0].x == 33.5 && project_canvas()->guide.v[0].angle == 90);
    edit_now((Edit){ .kind = EDIT_CANVAS_DELETE });
    CHECK(project_current()->canvas.n == 1 && project_canvas()->w == 4000);
    edit_now((Edit){ .kind = EDIT_CANVAS_DELETE });
    CHECK(project_current()->canvas.n == 1);        /* there is always one */

    /* the mode is only how it is seen */
    u32 c = at(700, 100), s;
    edit_now((Edit){ .kind = EDIT_PROJECT, .a = CM_GRAY, .v = 300 });
    s = shown(700, 100);
    CHECK((s & 255) == (s >> 8 & 255) && (s & 255) == color_grey(c) && at(700, 100) == c);
    edit_now((Edit){ .kind = EDIT_PROJECT, .a = CM_RGB, .v = 300 });
    CHECK(shown(700, 100) == c);
}

static volatile LONG frozen_ok;
static void look(Project *p, void *user)
{
    (void)user;
    u32 c;
    Sleep(150);                                     /* meanwhile somebody paints */
    if (compose_pick(p->canvas.v[0], 2000, 1200, &c) && c == 0xFFFFFFFF) InterlockedIncrement(&frozen_ok);
    project_free(p);
    InterlockedIncrement(&frozen_ok);
}

int main(void)
{
    jobs_start(nothing);
    paint_start(&(PaintEvents){ changed, refuse });
    Project *p = project_new("Test", CM_RGB, PRINT_COATED, 300, UNIT_PX);
    project_add(p, canvas_make("First", 4000, 3000, 0xFFFFFFFF, "Layer 1"), 0);
    paint_open(p);
    settle();
    strokes();
    layers();
    canvases();

    edit_now((Edit){ .kind = EDIT_LAYER_ADD, .text = "Layer" });
    paint_freeze(look, NULL);
    line(&red, 1900, 1200, 2100, 1200);
    CHECK(at(2000, 1200) == 0xFFFF0000);
    while (!frozen_ok) Sleep(5);
    Sleep(20);
    CHECK(frozen_ok == 2);

    /* how long a big, soft brush takes; printed, not judged: machines differ */
    const Brush big = { 0xFF3060C0, 500, 0, 1, .5f, .05f, false };
    for (int i = 0; i < project_canvas()->surface->n; i++) project_canvas()->surface->tiles[i].want = 1;
    paint_show();
    settle();
    double t = clock_now();
    line(&big, 300, 300, 3700, 2700);
    printf("paint    a soft stroke of 500 px over 4160 px, %d layers, all in view: %.0f ms, %d workers\n", project_canvas()->layer.n, (clock_now() - t) * 1000, jobs_workers());

    paint_open(NULL);
    settle();
    CHECK(!project_current() && !project_canvas());
    paint_stop();
    jobs_stop();
    return REPORT("paint");
}
