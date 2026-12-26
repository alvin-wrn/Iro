/* Layers made of curves: how they are drawn, changed, kept in a file and written as SVG. */
#include "doc/edit.h"
#include "doc/enlarge.h"
#include "doc/paint.h"
#include "doc/shape.h"
#include "files/export.h"
#include "files/project_file.h"
#include "gfx/widen.h"
#include "jobs/jobs.h"
#include "media/media.h"
#include "platform/clock.h"
#include "platform/fs.h"
#include "test.h"

static void nothing(void) { }
static void changed(bool structure) { (void)structure; }
static const char *said = "";
static void refused(const char *why) { said = why; }

static double area(const Path *p)
{
    double a = 0;
    for (int i = 0; i < p->sub.n; i++) {
        const Pt *q = p->pt.v + p->sub.v[i].first;
        double own = 0;
        for (int k = 0, n = p->sub.v[i].n; k < n; k++) own += (double)q[k].x * q[(k + 1) % n].y - (double)q[(k + 1) % n].x * q[k].y;
        CHECK(own >= 0);                /* all around the same way */
        a += own / 2;
    }
    return a;
}

static double wide(const char *d, float w, WidenCap c, WidenJoin j)
{
    Path p = { 0 }, o = { 0 };
    path_reset(&p, .01f);
    path_svg(&p, d);
    path_widen(&p, w, c, j, .01f, &o);
    double a = area(&o);
    path_free(&p);
    path_free(&o);
    return a;
}

static bool near_(double a, double b, double by) { if (fabs(a - b) <= by) return true; printf("         %g and not %g\n", a, b); return false; }

static u32 pixel(const Store *s, int x, int y) { const Block *b = store_get(s, x / TILE, y / TILE); return b ? b->px[y % TILE * TILE + x % TILE] : 0; }
static double ink(const Store *s) { double n = 0; for (int i = 0; i < s->w * s->h; i++) if (s->at[i]) for (int k = 0; k < TILE * TILE; k++) n += (s->at[i]->px[k] >> 24) / 255.; return n; }

static Origin *made(Form *f, u32 fill, u32 line, double width, double round, const double *m)
{
    Origin like = { .color = fill, .ink = line, .line = width, .round = round, .m = { 1, 0, 0, 0, 1, 0 } };
    if (m) memcpy(like.m, m, sizeof like.m);
    Origin *o = shape_origin(&like, f, "Forma");
    form_free(f);
    return o;
}

static double drawn(Origin *o) { Store *s = shapes_draw(o, 3, 3, NULL); double n = ink(s); store_free(s); origin_free(o); return n; }

static void drawing(void)
{
    const double pi = acos(-1);
    /* a line: its body and its ends */
    CHECK(near_(wide("M0 0L100 0", 10, END_FLAT, TURN_MITER), 1000, .01));
    CHECK(near_(wide("M0 0L100 0", 10, END_SQUARE, TURN_MITER), 1100, .01));
    CHECK(near_(wide("M0 0L100 0", 10, END_ROUND, TURN_MITER), 1000 + 25 * pi, .3));
    CHECK(near_(wide("M50 50", 10, END_ROUND, TURN_MITER), 25 * pi, .3));
    /* a corner: the two sides are one over the other inside of it */
    CHECK(near_(wide("M0 0L100 0L100 100", 10, END_FLAT, TURN_MITER), 2000 + 25, .01));
    CHECK(near_(wide("M0 0L100 0L100 100", 10, END_FLAT, TURN_BEVEL), 2000 + 12.5, .01));
    CHECK(near_(wide("M0 0L100 0L100 100", 10, END_FLAT, TURN_ROUND), 2000 + 25 * pi / 4, .1));
    CHECK(near_(wide("M0 0L100 0L0 5", 10, END_FLAT, TURN_MITER), wide("M0 0L100 0L0 5", 10, END_FLAT, TURN_BEVEL), .01));     /* too sharp */

    CHECK(near_(drawn(made(shape_box(10, 20, 210, 120), 0xFFFF0000, 0, 0, 0, NULL)), 20000, 1));
    CHECK(near_(drawn(made(shape_ellipse(100, 100, 300, 260), 0xFF00FF00, 0, 0, 0, NULL)), pi * 100 * 80, 12));
    CHECK(near_(drawn(made(shape_box(100, 100, 300, 300), 0, 0xFF0000FF, 10, 0, NULL)), 210 * 210 - 190 * 190, 2));
    CHECK(near_(drawn(made(shape_ellipse(100, 100, 300, 300), 0, 0xFF0000FF, 20, 0, NULL)), pi * (110 * 110 - 90 * 90), 40));
    CHECK(near_(drawn(made(shape_box(100, 100, 300, 300), 0xFFFF0000, 0, 0, 40, NULL)), 40000 - (4 - pi) * 1600, 8));
    CHECK(near_(drawn(made(shape_box(100, 100, 300, 300), 0xFFFF0000, 0, 0, 1e5, NULL)), pi * 10000, 40));           /* no more than half of each side */
    CHECK(near_(drawn(made(shape_star(300, 300, 100, 6, 1, 0), 0xFFFF0000, 0, 0, 0, NULL)), 1.5 * sqrt(3) * 10000, 12));
    CHECK(near_(drawn(made(shape_box(10, 20, 110, 70), 0xFFFF0000, 0, 0, 0, (double[9]){ 0, -2, 300, 3, 0, 0 })), 30000, 2));
    CHECK(drawn(made(shape_line(10, 10, 200, 10), 0, 0, 0, 0, NULL)) == 0);
    /* where two tiles meet nothing is seen: the same drawing, all of it in one, gives the same pixels */
    const double tilt[2][9] = { { 1, .13, 200, -.17, 1, 60 }, { 1, .13, 100, -.17, 1, 60 } };
    Store *cut = NULL, *whole = NULL;
    for (int i = 0; i < 2; i++) {
        Origin *q = made(shape_box(0, 10, 120, 130), 0xFFFF0000, 0xFF0000FF, 7, 0, tilt[i]);
        *(i ? &whole : &cut) = shapes_draw(q, 2, 1, NULL);
        origin_free(q);
    }
    int apart = 0;
    for (int y = 0; y < TILE; y++) for (int x = 100; x < 400; x++) for (int sh = 0; sh < 32; sh += 8) apart = imax(apart, abs((int)(pixel(cut, x, y) >> sh & 255) - (int)(x >= 100 ? pixel(whole, x - 100, y) >> sh & 255 : 0)));
    CHECK(near_(apart, 0, 2));
    store_free(cut);
    store_free(whole);
    /* the line goes over what fills it, and the two are as they are asked */
    Origin *o = made(shape_box(100, 100, 300, 300), 0xFFFF0000, 0xFF0000FF, 20, 0, NULL);
    Store *s = shapes_draw(o, 2, 2, NULL);
    CHECK(pixel(s, 200, 200) == 0xFFFF0000 && pixel(s, 95, 200) == 0xFF0000FF && pixel(s, 105, 200) == 0xFF0000FF && pixel(s, 88, 200) == 0 && pixel(s, 111, 200) == 0xFFFF0000);
    store_free(s);
    origin_free(o);

    Form *f = form_new(NULL), *g;
    f->plane = true;
    Path p = { .keep = true };
    path_reset(&p, .1f);
    path_svg(&p, "M0 0L5000 0C5000 10 6000 20 7000 300M10 10L20 10L20 20Z");
    form_take(f, &p, 1, 1, 0, 0);
    CHECK(f->loops == 2 && f->loop[0].open && !f->loop[1].open && f->loop[0].n == 3 && f->loop[1].n == 3 && f->node[2].p[NODE_AT][0] == 7000);
    StrBuf b = { 0 };
    form_write(f, &b);
    CHECK(!strcmp(b.s, "M0 0L5000 0C5000 10 6000 20 7000 300 M10 10L20 10L20 20Z"));
    int node;
    double t;
    CHECK(near_(form_closest(f, 3000, 150, &node, &t), 150, .01) && node == 0);             /* and not on the side that is not there */
    g = shape_rounded(f, 0);
    CHECK(g == f);
    form_free(g);
    form_free(f);
    sb_free(&b);
    path_free(&p);
}

/* ---- in a project ---- */

static const Canvas *cv(void) { return project_canvas(); }
static const Layer *top(void) { return &cv()->layer.v[cv()->layer.n - 1]; }

static void settle(void) { paint_wait(); jobs_drain_ui(); }

static u32 put(Origin *o, u32 id)
{
    if (!id) id = doc_new_id();
    edit_do((Edit){ .kind = EDIT_LAYER_ORIGIN, .layer = id, .a = 1, .origin = o });
    settle();
    return id;
}

static int times(const char *s, const char *what) { int n = 0; for (; (s = strstr(s, what)) != NULL; s++) n++; return n; }

static void in_project(void)
{
    char temp[MAX_PATH], iro[MAX_PATH + 40], svg[MAX_PATH + 40];
    GetTempPathA(sizeof temp, temp);
    snprintf(iro, sizeof iro, "%svector-test-%lu.iro", temp, GetCurrentProcessId());
    snprintf(svg, sizeof svg, "%svector-test-%lu.svg", temp, GetCurrentProcessId());
    Project *p = project_new("Vectores", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("Uno & <dos>", 600, 500, 0xFFFFFFFF, "Capa 1"), 0);
    paint_open(p);
    settle();
    u32 id = put(made(shape_box(100, 100, 300, 200), 0xFFFF0000, 0xFF0000FF, 8, 12, NULL), 0);
    CHECK(cv()->layer.n == 2 && top()->id == id && !strcmp(top()->name, "Forma") && origin_shape(top()->origin));
    CHECK(pixel(top()->store, 200, 150) == 0xFFFF0000 && pixel(top()->store, 200, 100) == 0xFF0000FF);
    CHECK(enlarge_any(cv()));

    /* its drawing is changed as a letter is, and undone */
    Form *f = form_new(origin_shape(top()->origin));
    form_drag(f, 1, NODE_AT, 400, 100, true);
    form_drag(f, 2, NODE_AT, 400, 200, true);
    edit_do((Edit){ .kind = EDIT_LETTER_PUT, .layer = id, .form = f });
    settle();
    CHECK(pixel(top()->store, 380, 150) == 0xFFFF0000);
    paint_undo();
    settle();
    CHECK(pixel(top()->store, 380, 150) == 0);
    paint_redo();
    settle();

    /* made bigger, its edge is drawn again */
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .layer = id, .m = { 0, 1.5, 1.5 }, .b = 1 });
    settle();
    int box[4];
    CHECK(store_bounds(top()->store, box) && box[2] - box[0] == 462 && box[3] - box[1] == 162);
    CHECK(top()->origin->m[0] == 1.5);
    paint_undo();
    settle();

    /* nobody paints on it */
    edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = id });
    said = "";
    paint_begin(&(Brush){ 0xFF00FF00, 40, 1, 1, 1, .1f, false });
    paint_to(200, 150);
    paint_end();
    settle();
    CHECK(!strcmp(said, "layer.is.shape"));

    Origin *open = made(shape_line(50, 400, 500, 450), 0, 0xFF00AA00, 6, 0, NULL);
    open->cap = CAP_ROUND;
    open->join = JOIN_BEVEL;
    u32 line = put(open, 0);
    Effects *e = effects_new(NULL);
    e->v[e->n] = fx_usual(FX_BLUR);
    e->v[e->n++].v[BLUR_RADIUS] = 5;
    edit_do((Edit){ .kind = EDIT_LAYER_EFFECTS, .layer = line, .fx = e });
    settle();

    Project *frozen = project_freeze(project_current());
    int missing = 0;
    const char *why = "";
    CHECK(project_save(frozen, iro, &missing));
    Project *q = project_load(iro, &why);
    CHECK(q && q->canvas.v[0]->layer.n == 3);
    for (int i = 1; q && i < 3; i++) {
        const Origin *a = frozen->canvas.v[0]->layer.v[i].origin, *b = q->canvas.v[0]->layer.v[i].origin;
        CHECK(b && origin_shape(b) && form_same(origin_shape(a), origin_shape(b)) && a->color == b->color && (a->ink & 0xFFFFFF) == (b->ink & 0xFFFFFF) && a->line == b->line && a->round == b->round && a->cap == b->cap && a->join == b->join);
    }
    if (q) project_free(q);

    ExportNote note = { 0 };
    ExportOptions o = { .format = FORMAT_SVG, .color = OUT_SRGB, .alpha = true, .note = &note };
    size_t n = 0;
    CHECK(!export_canvas(frozen, 0, &o, svg));
    char *s = fs_read(svg, &n);
    CHECK(s && note.vectors == 2 && !note.pixels && !note.halos && !note.blends);
    CHECK(s && times(s, "<path") == 2 && !times(s, "<image") && times(s, "stdDeviation=\"5\"") == 1 && times(s, "fill=\"#ff0000\" stroke=\"#0000ff\" stroke-width=\"8\"") == 1);
    CHECK(s && times(s, "stroke-linecap=\"round\" stroke-linejoin=\"bevel\"") == 1 && times(s, "Uno &amp; &lt;dos&gt;") + times(s, "Uno &amp; &lt;dos>") == 1 && times(s, "<g") == times(s, "</g>"));
    mem_free(s);
    project_free(frozen);

    /* a halo is a picture under it; what is painted, one too; a mask is a mask */
    e = effects_new(NULL);
    e->v[e->n++] = fx_usual(FX_HALO);
    edit_do((Edit){ .kind = EDIT_LAYER_EFFECTS, .layer = id, .fx = e });
    edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = cv()->layer.v[0].id });
    paint_begin(&(Brush){ 0xFF123456, 80, 1, 1, 1, .1f, false });
    paint_to(400, 300);
    paint_end();

    edit_select((Selection){ .kind = SELECT_RECT, .box = { 0, 380, 300, 500 } }, 0);
    edit_do((Edit){ .kind = EDIT_LAYER_MASK, .layer = line, .a = 1 });
    edit_do((Edit){ .kind = EDIT_LAYER_BLEND, .layer = line, .a = BLEND_MULTIPLY });
    edit_do((Edit){ .kind = EDIT_LAYER_OPACITY, .layer = line, .a = 55 });
    settle();
    frozen = project_freeze(project_current());
    note = (ExportNote){ 0 };
    CHECK(!export_canvas(frozen, 0, &o, svg));
    s = fs_read(svg, &n);
    CHECK(s && note.vectors == 2 && note.pixels == 1 && note.halos == 1 && !note.blends);
    CHECK(s && times(s, "<path") == 2 && times(s, "<image") == 3 && times(s, "<mask") == 1 && times(s, "mix-blend-mode:multiply") == 1 && times(s, "opacity=\"0.55\"") == 1 && times(s, "<g") == times(s, "</g>"));
    mem_free(s);
    project_free(frozen);
    fs_remove(iro);
    fs_remove(svg);
}

static void quick(void)
{
    Form *f = shape_empty();
    Path p = { .keep = true };
    path_reset(&p, 1);
    path_move(&p, 2000, 100);
    for (int i = 1; i < 2000; i++) path_line(&p, (float)(2000 + (100 + i % 7 * 260) * cos(i * .1)), (float)(2000 + (100 + i % 5 * 380) * sin(i * .1)));
    path_close(&p);
    form_take(f, &p, 1, 1, 0, 0);
    path_free(&p);
    Origin *o = made(f, 0xFFFF0000, 0xFF000000, 3, 0, NULL);
    double t = clock_now();
    Store *s = shapes_draw(o, 16, 16, NULL);
    printf("vector   2000 nodes over 16 Mpx: %.1f ms\n", (clock_now() - t) * 1000);
    store_free(s);
    origin_free(o);
}

int main(void)
{
    jobs_start(nothing);
    drawing();
    quick();
    paint_start(&(PaintEvents){ changed, refused });
    in_project();
    paint_stop();
    jobs_stop();
    return REPORT("vector");
}
