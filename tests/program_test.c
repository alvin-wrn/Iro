/* Programs over a real project: the same edits as the interface, one step to go back to, and
   formulas that go on after it, are undone with it, and come back from the file. */
#include "doc/compose.h"
#include "doc/refs.h"
#include "files/picture.h"
#include "files/project_file.h"
#include "jobs/jobs.h"
#include "media/media.h"
#include "platform/fs.h"
#include "platform/win.h"
#include "script/session.h"
#include "test.h"

static void changed(bool s) { (void)s; }
static const char *refusal;
static void refused(const char *why) { refusal = why; }

static struct { bool done, ok; char out[4000]; ScriptError e; } last;
static void ended(bool ok, const char *out, const ScriptError *e, void *user)
{
    (void)user;
    last.done = true;
    last.ok = ok;
    snprintf(last.out, sizeof last.out, "%s", out);
    last.e = *e;
}

static bool gives(const char *text, const char *want)
{
    memset(&last, 0, sizeof last);
    session_run(text, ended, NULL);
    paint_wait();
    jobs_drain_ui();
    size_t n = strlen(last.out);
    if (n && last.out[n - 1] == '\n') last.out[n - 1] = 0;
    if (last.ok && !strcmp(last.out, want)) return true;
    printf("program  \"%s\"\n         gives \"%s\" %s %s (%d)\n", text, last.out, last.ok ? "" : last.e.why, last.e.what, last.e.line);
    return false;
}

static bool fails(const char *text, const char *why, int line)
{
    memset(&last, 0, sizeof last);
    u32 before = paint_changes();
    session_run(text, ended, NULL);
    paint_wait();
    jobs_drain_ui();
    if (!last.ok && !strcmp(last.e.why, why) && last.e.line == line && paint_changes() == before) return true;
    printf("program  \"%s\"\n         %s with %s %s in %d\n", text, last.ok ? "goes well" : "fails", last.e.why, last.e.what, last.e.line);
    return false;
}

static void sync(void) { paint_wait(); jobs_drain_ui(); }
static void undo(void) { paint_undo(); sync(); }
static void open_new(void)
{
    Project *p = project_new("Test", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("One", 600, 400, 0xFFFFFFFFu, "Base"), 0);
    paint_open(p);
    sync();
}

static u32 at(int x, int y)
{
    u32 c = 0;
    paint_wait();
    return compose_pick(project_canvas(), x, y, &c) ? c & 0xFFFFFF : 0x12345678;
}

static void drawings(void)
{
    open_new();
    CHECK(gives("r = Shape(\"rectangle\", 100, 100, 200, 100, color = #ff0000, stroke = #0000ff, stroke_width = 10, name = \"Box\")\nprint(r.kind, r.color, r.stroke, r.stroke_width, r.x, r.width, r.name)", "shape #ff0000 #0000ff 10 95 210 Box"));
    CHECK(at(200, 150) == 0xFF0000 && at(100, 150) == 0x0000FF);
    CHECK(gives("r.path", "M100 100L300 100L300 200L100 200Z"));
    CHECK(gives("print(r.nodes.length, r.nodes[1].x, r.nodes[1].layer == r)", "4 300 true"));
    /* a node follows a number of the project, and is moved with it */
    CHECK(gives("far = 400\ndoc.layers[\"Box\"].nodes[1].x = far\nr.nodes[1].x", "400"));
    CHECK(at(300, 110) == 0xFF0000);
    CHECK(gives("far = 300\nr.nodes[1].x", "300"));
    CHECK(gives("r.color = none\nr.color == none", "true") && at(200, 150) == 0xFFFFFF && at(100, 150) == 0x0000FF);
    CHECK(gives("r.stroke = none\nr.color = #00ff00\nr.round = 20\nprint(r.round, r.stroke_width)", "20 0") && at(200, 150) == 0x00FF00 && at(101, 101) == 0xFFFFFF);
    undo();
    CHECK(at(200, 150) == 0xFFFFFF);
    CHECK(gives("p = Shape(\"M10 10L110 10C110 60 60 60 60 110\", color = none, stroke = #000000, stroke_width = 4, cap = \"round\", join = \"bevel\")\nprint(p.cap, p.join, p.path, p.nodes.length)", "round bevel M10 10L110 10C110 60 60 60 60 110 3"));
    CHECK(at(60, 10) == 0 && at(40, 60) == 0xFFFFFF);
    CHECK(gives("p.split(0, .5)\nprint(p.nodes.length, p.nodes[1].x)", "4 60"));
    CHECK(gives("p.nodes[1].delete()\np.nodes.length", "3"));
    CHECK(gives("s = Shape(\"star\", 300, 200, 100, 5, .5, color = #112233)\nprint(s.nodes.length, s.nodes[0].x, s.nodes[0].y, Shape(\"polygon\", 100, 100, 50, 6).nodes.length, Shape(\"ellipse\", 0, 0, 50, 40).height, Shape(\"line\", 0, 0, 50, 0, stroke = #ff0000).stroke)", "10 300 100 6 40 #ff0000"));
    CHECK(fails("Shape(\"star\", 1, 2, 3, 2)", "script.arguments", 1));
    CHECK(fails("Shape(\"nothing\")", "script.arguments", 1));
    CHECK(fails("s.cap = \"sharp\"", "script.one.of", 1));
}

/* Where a text goes, and with which fonts. */
static void ways(void)
{
    open_new();
    CHECK(gives("t = Text(\"One two three\", size = 40, color = #000000)\nprint(t.flow, t.columns, t.valign, t.fit, t.curve, t.frame, t.fallbacks.length, t.wrap_height)", "across left top false none none 0 0"));
    CHECK(gives("t.curve = \"M100 300C200 100 400 100 500 300\"\nprint(t.curve, t.frame, t.nodes.length, t.nodes[0].layer == t)", "M100 300C200 100 400 100 500 300 none 2 true"));
    CHECK(gives("far = 450\nt.nodes[1].x = far", "") && gives("far = 480\nt.nodes[1].x", "480"));
    CHECK(gives("t.fit = true\nt.slide = 12\nt.rise = 5\nprint(t.fit, t.slide, t.rise)", "true 12 5"));
    undo();
    CHECK(gives("print(t.fit, t.slide)", "false 0"));
    /* a drawing says where, and goes on saying it */
    CHECK(gives("e = Shape(\"ellipse\", 50, 50, 300, 300, color = none, stroke = #ff0000)\nt.frame = e\nt.align = \"center\"\nt.valign = \"middle\"\nt.fit = true\nprint(t.curve, t.nodes.length, t.width > 200, t.width < 301, t.x > 49)", "none 4 true true true"));
    CHECK(gives("was = t.nodes[1].x!\nwide = 300\ne.width = wide", "") && gives("wide = 420", "") && gives("print(t.nodes[1].x != was, t.width > 280)", "true true"));
    CHECK(gives("t.frame = none\nt.fit = false\nt.wrap = 300\nt.wrap_height = 200\nt.valign = \"bottom\"\nprint(t.frame, t.wrap_height, t.valign)", "none 200 bottom"));
    CHECK(gives("low = t.y!\nt.valign = \"top\"\nlow - t.y > 50", "true"));
    CHECK(gives("t.flow = \"upright\"\nt.columns = \"right\"\nprint(t.flow, t.columns, t.height > t.width / 2)", "upright right true"));
    CHECK(gives("t.fallbacks = [\"MS Gothic\", \"Segoe UI Symbol/Regular\"]\nt.fallbacks", "[MS Gothic/Regular, Segoe UI Symbol/Regular]"));
    CHECK(fails("t.fallbacks = [\"No such font\"]", "script.no.font", 1) && fails("t.flow = \"up\"", "script.one.of", 1) && fails("t.curve = \"nothing\"", "script.need.path", 1));
    /* it comes back from its file, and looks the same */
    char path[MAX_PATH + 32];
    const char *why = NULL;
    int missing = 0;
    GetTempPathA(MAX_PATH, path);
    strcat(path, "iro_ways.iro");
    CHECK(gives("t.text = \"A\xE6\x9B\xB8\xE3\x80\x8C\xE3\x81\x82\xE3\x80\x8D\"\nt.fit = true\nt.frame = \"M20 20H500V350H20Z\"\nt.slide = 3\nedge = 350\nt.nodes[2].y = edge", ""));
    CHECK(project_save(project_current(), path, &missing));
    Project *r = project_load(path, &why);
    CHECK(r != NULL);
    if (r) {
        const Origin *a = canvas_layer(project_canvas())->origin, *b = NULL;
        for (int i = 0; i < r->canvas.v[0]->layer.n; i++) if (r->canvas.v[0]->layer.v[i].origin && r->canvas.v[0]->layer.v[i].origin->kind == ORIGIN_TEXT) b = r->canvas.v[0]->layer.v[i].origin;
        for (int i = 0; i < project_canvas()->layer.n; i++) if (project_canvas()->layer.v[i].origin && project_canvas()->layer.v[i].origin->kind == ORIGIN_TEXT) a = project_canvas()->layer.v[i].origin;
        CHECK(b && a && b->flow == a->flow && b->rightward && b->fill && b->place == TEXT_INSIDE && form_same(a->rail, b->rail) && b->slide == 3 && b->wide == 300 && b->high == 200 && b->spares == 2 && r->rules && r->rules->bind.n && r->rules->bind.v[r->rules->bind.n - 1].id == b->rail->node[2].id && !strcmp(b->spare[1].family, "Segoe UI Symbol") && !strcmp(a->spare[0].res, b->spare[0].res));
        Store *s = a ? media_draw(r, b, 4, 4) : NULL, *q = a ? media_draw(project_current(), a, 4, 4) : NULL;
        CHECK(s && q && s->w == q->w && s->h == q->h);
        for (int i = 0, off = 0; s && q && i < s->w * s->h; i++) { off += !s->at[i] != !q->at[i] || (s->at[i] && memcmp(s->at[i]->px, q->at[i]->px, sizeof s->at[i]->px)); if (i == s->w * s->h - 1) CHECK(!off); }
        store_free(s);
        store_free(q);
    }
    project_free(r);
    DeleteFileA(path);
    const char *look = getenv("IRO_LOOK");      /* to be looked at by somebody */
    if (look) {
        char all[4000];
        open_new();
        snprintf(all, sizeof all, "c = Canvas(\"look\", 1500, 900)\n"
            "a = Text(\"\xE7\xB8\xA6\xE6\x9B\xB8\xE3\x81\x8D\xE3\x80\x8C\xE3\x81\x82\xE3\x83\xBC\xE3\x80\x8D\xE3\x80\x81\xE6\x9C\x80\xE5\xBE\x8C\xE3\x80\x82\\nIro 2026 \xE8\x89\xB2\", size = 44, color = #202020, fallbacks = [\"MS Gothic\", \"Segoe UI Symbol\"], x = 60, y = 40)\na.flow = \"down\"\n"
            "b = Text(\"Every line grows until it fills the circle that somebody drew\", size = 44, color = #202020, fallbacks = [\"MS Gothic\", \"Segoe UI Symbol\"], x = 0, y = 0)\nb.align = \"center\"\nb.fit = true\nb_ = Shape(\"ellipse\", 250, 30, 380, 380, color = #e8dccb)\nb.frame = b_\nb_.opacity = 30\n"
            "d = Text(\"FILL\\nany shape with as many words as there are\", size = 44, color = #202020, fallbacks = [\"MS Gothic\", \"Segoe UI Symbol\"], x = 0, y = 0)\nd.fit = true\nd.align = \"center\"\nd_ = Shape(\"M700 50C800 0 900 80 1000 40L1080 380C950 420 800 340 660 400Z\", color = #dfe6ea)\nd.frame = d_\nd_.opacity = 30\n"
            "k = Text(\"Along a curve that is drawn \xE2\x99\x9E \xE6\x9B\xB8\", size = 44, color = #202020, fallbacks = [\"MS Gothic\", \"Segoe UI Symbol\"], x = 0, y = 0)\nk.curve = \"M60 760C300 480 500 860 800 560\"\n"
            "u = Text(\"UPRIGHT\\nTEXT\", size = 44, color = #202020, fallbacks = [\"MS Gothic\", \"Segoe UI Symbol\"], x = 1150, y = 40)\nu.flow = \"upright\"\nu.columns = \"right\"\n"
            "v = Text(\"Words in the middle of their box, whatever they say\", size = 44, color = #202020, fallbacks = [\"MS Gothic\", \"Segoe UI Symbol\"], x = 0, y = 0)\nv.wrap = 340\nv.wrap_height = 360\nv.align = \"center\"\nv.valign = \"middle\"\nv.x = 1000\n"
            "w = Text(\"\xE8\x89\xB2\xE5\xBD\xA9\xE3\x81\xAE\xE8\xAA\xBF\xE5\x92\x8C\xE3\x82\x92\xE6\xA5\xBD\xE3\x81\x97\xE3\x82\x80\", size = 44, color = #202020, fallbacks = [\"MS Gothic\", \"Segoe UI Symbol\"], x = 0, y = 0)\nw.flow = \"down\"\nw.fit = true\nw.wrap = 260\nw.wrap_height = 330\nw.x = 700\nw.y = 520\nc.export(\"%s.png\")\nc.export(\"%s.svg\")", look, look);
        CHECK(gives(all, ""));
    }
}

/* Only a part of it goes to the file, on nothing. */
static Picture part_of(const char *how, const char *name)
{
    char folder[MAX_PATH], path[MAX_PATH + 32], text[600];
    const char *why = NULL;
    Picture q = { 0 };
    GetTempPathA(sizeof folder, folder);
    for (char *s = folder; *s; s++) if (*s == '\\') *s = '/';
    snprintf(path, sizeof path, "%s%s", folder, name);
    snprintf(text, sizeof text, how, path);
    if (gives(text, "")) CHECK(picture_read_file(path, &q, &why));
    DeleteFileA(path);
    return q;
}

static u32 dot(const Picture *q, int x, int y) { return q->px && x < q->w && y < q->h ? q->px[(size_t)y * (size_t)q->w + (size_t)x] : 0x12345678; }

/* How big a layer is, said as a relation. */
static void as_long(void)
{
    open_new();
    CHECK(gives("a = Shape(\"rectangle\", 100, 100, 200, 100, color = #ff0000)\nd = doc.relate(\"distance\", a, a, 300, from = \"top left\", to = \"top right\")\nd.offset = -20\nprint(a.x, a.width, a.height, d.value, d.offset)", "100 300 100 300 -20"));
    CHECK(at(395, 150) == 0xFF0000 && at(405, 150) == 0xFFFFFF);
    CHECK(gives("side = 150\nd.value = side\na.width", "150") && gives("side = 250\na.width", "250"));
}

static void parts(void)
{
    open_new();
    CHECK(gives("a = Shape(\"rectangle\", 100, 90, 60, 200, color = #ff0000, name = \"A\")\nb = Shape(\"rectangle\", 130, 150, 300, 50, color = #0000ff, name = \"B\")\ng = Group(\"G\", [a, b])\nh = Shape(\"rectangle\", 10, 10, 20, 20, color = #00ff00, name = \"H\")\nh.visible = false", ""));
    Picture q = part_of("a.export(\"%s\")", "iro_part.png");
    CHECK(q.w == 60 && q.h == 200 && dot(&q, 0, 0) == 0xFFFF0000 && dot(&q, 50, 80) == 0xFFFF0000);     /* what covers it is not there */
    picture_free(&q);
    q = part_of("g.export(\"%s\")", "iro_part.png");
    CHECK(q.w == 330 && q.h == 200 && dot(&q, 50, 80) == 0xFF0000FF && !(dot(&q, 200, 10) >> 24));
    picture_free(&q);
    q = part_of("doc.export(\"%s\", only = [b, h])", "iro_part.png");
    CHECK(q.w == 600 && q.h == 400 && dot(&q, 15, 15) == 0xFF00FF00 && dot(&q, 300, 170) == 0xFF0000FF && !(dot(&q, 110, 100) >> 24) && !(dot(&q, 500, 300) >> 24));
    picture_free(&q);
    q = part_of("doc.export(\"%s\", only = [b, h], trim = true)", "iro_part.png");
    CHECK(q.w == 420 && q.h == 190);
    picture_free(&q);
    CHECK(gives("b.visible = false", ""));
    q = part_of("g.export(\"%s\")", "iro_part.png");            /* what is hidden inside of it stays so */
    CHECK(q.w == 60 && q.h == 200);
    picture_free(&q);
    CHECK(gives("print(doc.layers[\"A\"].visible, doc.layers[\"H\"].visible)", "true false") && at(500, 300) == 0xFFFFFF);
    CHECK(gives("n = Layer(\"N\")", "") && fails("n.export(\"C:/iro_nothing.png\")", "export.error.empty", 1));
    CHECK(fails("doc.export(\"C:/iro_nothing.png\", only = 3)", "script.need.thing", 1));
}

static void example(void)
{
    /* the one it was asked for with */
    CHECK(gives("x = 0 ... 5\neach x\n     layer = Layer(`layer ${x+1}`)\n     layer.index = x\n     guide = layer.guides[0] = Guide(`${layer.name} guide`)\n     guide.x = .5*doc.width\n     guide.y = .5*doc.height", ""));
    const Canvas *c = project_canvas();
    CHECK(c->layer.n == 7 && c->guide.n == 6 && !strcmp(c->layer.v[0].name, "layer 1") && !strcmp(c->layer.v[5].name, "layer 6"));
    for (int i = 0; i < 6; i++) {
        char want[64];
        snprintf(want, sizeof want, "layer %d guide", i + 1);
        CHECK(!strcmp(c->guide.v[i].name, want) && c->guide.v[i].layer == c->layer.v[i].id && c->guide.v[i].x == 300 && c->guide.v[i].y == 200);
    }
    /* it follows the document, whoever changes it */
    edit_do((Edit){ .kind = EDIT_CANVAS_SIZE, .a = 1000, .b = 400 });
    sync();
    c = project_canvas();
    CHECK(c->guide.v[0].x == 500 && c->guide.v[5].x == 500 && gives("doc.layers[2].guides[0].x", "500"));
    undo();
    CHECK(project_canvas()->guide.v[0].x == 300);
    /* a drag does not take it away from its formula */
    Guide g = project_canvas()->guide.v[0];
    g.x = 77;
    edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = 0, .guide = g });
    sync();
    CHECK(project_canvas()->guide.v[0].x == 300);
    CHECK(gives("doc.guides[\"layer 1 guide\"].x = 77\ndoc.guides[\"layer 1 guide\"].x", "77"));
    undo();
    undo();                             /* the drag is a step, though nothing came of it */
    /* all of the program was one step */
    undo();
    CHECK(project_canvas()->layer.n == 1 && project_canvas()->guide.n == 0 && !project_current()->rules);
    paint_redo();
    sync();
    CHECK(project_canvas()->layer.n == 7 && project_current()->rules && project_current()->rules->bind.n == 18);
    undo();
}

static void all_or_nothing(void)
{
    CHECK(fails("Layer('a')\nLayer('b')\nnothing()", "script.unknown", 3) && project_canvas()->layer.n == 1);
    CHECK(fails("doc.layers[0].locked = true\ndoc.layers[0].x = 5\ndoc.layers[0].fill(#f00)", "layer.is.locked", 3));
    CHECK(fails("doc.layers[4]", "script.index", 1) && fails("doc.layers[\"no\"]", "script.no.name", 1) && fails("doc.width = 'a'", "script.need.number", 1));
    CHECK(fails("doc.widht", "script.property", 1) && fails("doc.active.blend = 'mul'", "script.one.of", 1) && fails("Layer('a', opasity = 3)", "script.property", 1));
    CHECK(fails("a = Layer('a')\nb = Layer('b')\na.opacity = b.opacity\nb.opacity = a.opacity", "script.cycle", 4));
    /* the same when nothing is worth another thing on the way, so that only the formulas tell */
    CHECK(fails("a = Layer('a')\nb = Layer('b')\nc = Layer('c')\na.opacity = b.opacity\nb.opacity = c.opacity\nc.opacity = a.opacity", "script.cycle", 6));
    /* what speaks of all follows all, also what is done by hand */
    CHECK(gives("k = Layer('k')\nk.opacity = doc.layers.length * 10\nk.opacity", "20"));
    edit_do((Edit){ .kind = EDIT_LAYER_ADD });
    sync();
    CHECK(gives("k.opacity", "30"));
    undo();
    undo();
    CHECK(project_canvas()->layer.n == 1);
    CHECK(fails("Image(\"C:\\\\not there.png\")", last.e.why, 1) && fails("doc.paint([[1,1]])", "script.property", 1));
    CHECK(gives("a = Layer('gone')\na.delete()\ndoc.layers.length", "1") && fails("a.name", "script.gone", 1));
    /* only looking is not a step */
    u32 n = paint_changes();
    CHECK(gives("doc.width + doc.height!", "1000") && paint_changes() == n);
}

static void tools(void)
{
    CHECK(gives("l = Layer('paint')\nl.fill(#336699)\ndoc.pixel(10, 10)", "#336699") && at(300, 200) == 0x336699);
    undo();
    CHECK(at(10, 10) == 0xFFFFFF);
    /* the pixels of before are not touched by a stroke in the middle of a program */
    CHECK(gives("l = doc.layers[0]\nl.fill(#ff0000)", "") && at(100, 100) == 0xFF0000);
    CHECK(gives("doc.layers[0].paint([[20, 100], [200, 100]], size = 30, color = #0000ff, hardness = 100)", "") && at(100, 100) == 0x0000FF && at(100, 130) == 0xFF0000);
    undo();
    CHECK(at(100, 100) == 0xFF0000);
    /* a brush written point by point, and one that turns */
    CHECK(gives("doc.layers[0].paint([[100, 100]], size = 80, shape = ['#..#'], color = #0000ff)", "") && at(100, 100) == 0xFF0000 && at(70, 100) == 0x0000FF && at(130, 100) == 0x0000FF);
    undo();
    CHECK(gives("doc.layers[0].paint([[100, 100]], radius = 40, shape = [[1, 1, 1, 1, 1, 1]], angle = [[0, 0], [100, 180]], start = 50, color = #0000ff)", "") && at(100, 70) == 0x0000FF && at(70, 100) == 0xFF0000 && gives("doc.layers[0].fill(#ff0000)", ""));
    CHECK(gives("doc.layers[0].paint([[100, 100]], radius = 40, shape = [[1, 1, 1, 1, 1, 1]], angle = 90, color = #0000ff)", "") && at(100, 70) == 0x0000FF && at(70, 100) == 0xFF0000);
    undo();
    CHECK(gives("doc.layers[0].paint([[60, 60], [160, 60]], size = 60, spacing = 100, shape = ['######'], angle = [[0, 0], [60, 90], [120, 0]], color = #0000ff)", "") && at(40, 60) == 0x0000FF && at(120, 40) == 0x0000FF && at(60, 40) == 0xFF0000);
    undo();
    CHECK(fails("doc.layers[0].paint([[1, 1]], shape = 'nothing')", "script.one.of", 1) && fails("doc.layers[0].paint([[1, 1]], angle = [[0, 1]])", "script.need.points", 1));
    CHECK(fails("doc.layers[0].paint([[1, 1]], brush = 'nobody')", "script.no.name", 1));
    CHECK(fails("doc.layers[0].paint([[20, 100], [200, 100]], size = 30)\nno", "script.unknown", 2) && at(100, 100) == 0xFF0000);
    /* only where it is selected, and then the selection */
    CHECK(gives("doc.select('rect', 50, 50, 100, 80)\ndoc.selection", "[50, 50, 100, 80]") && gives("doc.active.fill(#00ff00)", "") && at(60, 60) == 0x00FF00 && at(160, 60) == 0xFF0000);
    CHECK(gives("doc.select('none')\n[doc.selection]", "[none]") && gives("doc.active.erase([[60, 60]], size = 10)\ndoc.pixel(60, 60)", "#ffffff"));
    /* effects, by hand and in formulas */
    CHECK(gives("s = Layer('s')\ndoc.select('ellipse', 200, 100, 100, 100)\ns.fill(#000)\ndoc.select('none')\nh = s.effect('halo', right = doc.width / 20)\nh.right", "30"));
    CHECK(gives("h.tips = 50\nh.hollows = 20\nh.light = 200\n[h.tips, h.hollows, h.light]", "[50, 20, 200]"));
    CHECK(gives("h.symmetry = 'none'\nh.points = [[-1, 0, #ff0000, 0], [1, 0, #0000ff, 0], [0, 0, 'auto', 60]]\nh.points[2]", "[0, 0, auto, 60]") && fails("h.points = [[0, 0, 'other', 60]]", last.e.why, 1));
    CHECK(gives("f = s.effect('fill', shape = 'linear', stops = [[1, #0000ff, 50], [0, #ff0000]], relative = 'document', angle = doc.width / 10)\n[f.stops[0][1], f.stops[1][2], f.relative, f.angle]", "[#ff0000, 50, document, 60]"));
    CHECK(gives("f.color = #00ff00\nf.shape = 'solid'\nf.stops[0][1]", "#00ff00") && fails("f.stops = [1, 2]", "script.need.stops", 1) && fails("f.shape = 'round'", "script.one.of", 1) && gives("f.delete()\ns.effects.length", "1"));
    CHECK(gives("s.effect('blur', radius = 4)\n[s.effects.length, s.effects[1].radius, s.effects['halo'].right]", "[2, 4, 30]"));
    CHECK(gives("s.effects[1].index = 0\ndoc.width = 800\n[s.effects[0].kind, s.effects[1].right]", "[blur, 40]"));
    CHECK(gives("h.points = [[0, 0, #ff0000], [1, 0, #ff8800, 0]]\nh.points.length", "2") && gives("s.effects[0].delete()\ns.effects.length", "1"));
    /* moving, by what it is worth and by functions */
    CHECK(gives("s.x = 10\ns.y = 20\n[s.x, s.y, s.width, s.height]", "[10, 20, 100, 100]") && gives("s.move(5, -5)\n[s.x, s.y]", "[15, 15]"));
    CHECK(gives("s.width = 200\nabs(s.width - 200) <= 2 and s.x == 15", "true") && gives("s.flip('right')\nabs(s.height - 200) <= 2", "true"));
    CHECK(gives("m = s.mirror()\n[m.kind, m.of.name]", "[mirror, s]") && gives("m.mask('show')\ns.masked", "true") && gives("m.delete()\ns.mask('remove')\ns.masked", "false"));
    CHECK(gives("s.x = (doc.width - s.width) / 2\nabs(s.x + s.width / 2 - 400) <= 1", "true") && gives("s.scale(.5)\nabs(s.x + s.width / 2 - 400) <= 1 and s.width < 60", "true"));
    CHECK(gives("g = Group('both', [doc.layers[0], s])\ng.visible = false\n[s.parent.name, doc.groups.length]", "[both, 1]") && gives("g.ungroup()\n[s.parent]", "[none]"));
    /* a size that follows something: its pixels are not scaled again when it did not change */
    CHECK(gives("s.width = doc.width / 4\nabs(s.width - 200) <= 2", "true"));
    { const Store *was = NULL; const Canvas *c = project_canvas(); was = c->layer.v[c->layer.n - 1].store;
      CHECK(gives("doc.layers[0].opacity = 90", "") && gives("doc.layers[0].opacity = 100", "")); c = project_canvas(); CHECK(c->layer.v[c->layer.n - 1].store == was); }
    CHECK(gives("s.width = 50\ns.width < 53", "true"));
    /* relations, arcs and curves */
    CHECK(gives("a = Guide('a', x = 100)\nb = Guide('b', x = 180)\nr = doc.relate('distance', a, b, 60)\nb.x - a.x", "60") && gives("r.value = doc.height / 4\nabs(b.x - a.x)", "100"));
    CHECK(gives("e1 = Guide('e1', x = 0)\ne2 = Guide('e2', x = 5)\nr2 = doc.relate('distance', e1, e2, 10)\nr2.value = d1 * 2\nd2", "200") && gives("d1 = 30\n[d1, d2, abs(e2.x - e1.x)]", "[30, 60, 60]"));
    CHECK(fails("d1 = d2", "script.cycle", 1) && fails("d3 + 1", "script.unknown", 1) && host_dimension(project_current(), project_canvas()->relation.v[1].id) == 2);
    {
        StrBuf o = { 0 };
        const Rules *u = project_current()->rules;
        host_show(project_current(), u->bind.v[rules_bind(u, project_canvas()->relation.v[1].id, "value")].formula, &o);
        CHECK(!strcmp(o.s, "d1 * 2"));
        sb_free(&o);
    }
    CHECK(gives("c = Arc(100, 100, doc.height / 8)\nc.radius", "50") && gives("k = Curve([[0, 0], [100, 50], [200, 0]], closed = true, name = 'k')\nk.points[1]", "[100, 50]"));
    CHECK(gives("k.points = [[0, 0], [doc.width, 50], [200, 0]]\ndoc.width = 900\nk.points[1][0]", "900"));
    /* canvases, each with its own */
    CHECK(gives("n = Canvas('Two', 100, 50)\nq = Guide('q')\nq.x = doc.width / 2\n[doc.name, q.x, doc.canvases.length]", "[Two, 50, 2]"));
    CHECK(gives("doc.project.canvas = doc.canvases[0]\nn.width = 300\n[doc.name, q.x]", "[One, 150]"));
}

/* The references of layers and of the canvas, guides that end, and what is tied to them. */
static void references(void)
{
    open_new();                         /* 600 x 400 */
    CHECK(gives("l = Line(100, 300, 300, 300)\n[l.length, l.angle, l.x2, l.y2]", "[200, 0, 300, 300]") && gives("l.length = doc.width / 6\nl.length", "100"));
    CHECK(gives("doc.references", "[]") && gives("doc.references = \"all\"\ndoc.references.length", "6") && gives("doc.references = [\"corners\", \"center\"]\ndoc.references", "[corners, center]"));
    CHECK(gives("doc.references = none\ndoc.references", "[]") && fails("doc.references = [\"no\"]", "script.one.of", 1));
    /* what it was asked for with: the end of a guide, from the lower left corner of the canvas */
    CHECK(gives("doc.relate(\"distance\", l, \"bottom left\", 50, along = \"x\", from = \"start\")\ndoc.relate(\"distance\", l, \"bottom left\", 30, along = \"y\", from = \"start\")\n"
                "[min(l.x, l.x2), max(l.y, l.y2)]", "[50, 370]"));
    CHECK(gives("doc.height = 500\n[min(l.x, l.x2), max(l.y, l.y2)]", "[50, 470]"));
    /* and the middle of the lower side of a layer, from the centre of another */
    CHECK(gives("a = Layer(\"a\")\ndoc.select(\"rect\", 200, 100, 80, 40)\na.fill(#ff0000)\nb = Layer(\"b\")\ndoc.select(\"rect\", 400, 300, 60, 60)\nb.fill(#0000ff)\ndoc.select(\"none\")\n"
                "u = doc.relate(\"distance\", b, a, 50, along = \"x\", from = \"bottom\", to = \"center\")\nv = doc.relate(\"distance\", b, a, 100, along = \"y\", from = \"bottom\", to = \"center\")\n"
                "[abs(b.x + b.width / 2 - a.x - a.width / 2), abs(b.y + b.height - a.y - a.height / 2)]", "[50, 100]"));
    CHECK(gives("[u.from_point, u.to_point, u.from.name]", "[bottom, center, b]") && gives("a.x = 10\nabs(b.x + b.width / 2 - a.x - a.width / 2)", "50"));
    CHECK(gives("a.references = [\"diagonals\", \"sides\"]\na.references", "[sides, diagonals]"));
    /* lines of a layer too */
    CHECK(gives("g = Guide(\"g\", x = 500, y = 200, angle = 80)\nw = doc.relate(\"parallel\", a, g, from = \"left side\")\ng.angle", "90") && gives("w.from_point", "left side"));
    CHECK(gives("p = Rectangle(20, 20, 100, 60)\nq = Polygon(300, 200, 50, 6)\n[p.parent, doc.groups.length]", "[none, 2]") && fails("Polygon(1, 1, 50, 2)", "script.arguments", 1));
    char iro[MAX_PATH + 40], temp[MAX_PATH];
    const char *why;
    int missing;
    GetTempPathA(MAX_PATH, temp);
    snprintf(iro, sizeof iro, "%siro_refs_%lu.iro", temp, GetCurrentProcessId());
    gives("doc.references = \"center\"", "");
    Project *f = project_freeze(project_current()), *r = NULL;
    CHECK(project_save(f, iro, &missing) && (r = project_load(iro, &why)) != NULL);
    if (r) {
        const Canvas *x = f->canvas.v[f->active], *y = r->canvas.v[r->active];
        CHECK(y->marks == REFS_CENTER && x->relation.n == y->relation.n && y->layer.n > 1 && y->layer.v[1].marks == (REFS_SIDES | REFS_DIAGONALS) && x->guide.n == y->guide.n);
        for (int i = 0; i < imin(x->relation.n, y->relation.n); i++) {
            const Relation *m = &x->relation.v[i], *n = &y->relation.v[i];
            CHECK(m->kind == n->kind && m->along == n->along && m->a.kind == n->a.kind && m->a.part == n->a.part && m->b.part == n->b.part && fabs(m->value - n->value) < 1e-6);
        }
        for (int i = 0; i < x->guide.n; i++) {          /* the plain ones go first in the file */
            const Guide *m = &x->guide.v[i];
            int k = 0;
            while (k < y->guide.n && (fabs(m->x - y->guide.v[k].x) + fabs(m->y - y->guide.v[k].y) + fabs(m->angle - y->guide.v[k].angle) + fabs(m->length - y->guide.v[k].length) > 1e-5)) k++;
            CHECK(k < y->guide.n || (!m->length && y->guide.v[0].angle == m->angle));
        }
        project_free(r);
    }
    project_free(f);
    DeleteFileA(iro);
}

/* Leaning, four corners, and a brush out of a layer. */
static void shapes(void)
{
    open_new();
    CHECK(gives("s = Layer(\"s\")\ndoc.select(\"rect\", 200, 100, 100, 100)\ns.fill(#000000)\ndoc.select(\"none\")\ns.skew(45)\n[abs(s.x - 150) < 3, abs(s.y - 100) < 3, abs(s.width - 200) < 5, abs(s.height - 100) < 5]", "[true, true, true, true]"));
    CHECK(at(290, 105) == 0 && at(205, 105) == 0xFFFFFF && at(160, 195) == 0);
    undo();
    CHECK(gives("s = Layer(\"s\")\ndoc.select(\"rect\", 200, 100, 100, 100)\ns.fill(#000000)\ndoc.select(\"none\")\ns.distort([[200, 100], [300, 100], [400, 300], [100, 300]])\n[abs(s.x - 100) < 5, abs(s.y - 100) < 3, abs(s.width - 300) < 9, abs(s.height - 200) < 6]", "[true, true, true, true]"));
    CHECK(at(210, 101) == 0 && at(110, 101) == 0xFFFFFF && at(120, 295) == 0 && at(390, 295) == 0);
    CHECK(fails("s.distort([[0, 0], [10, 0], [2, 2], [0, 10]])", "script.arguments", 1) && fails("s.distort([[0, 0], [10, 0]])", "script.need.points", 1));
    undo();
    CHECK(gives("s = Layer(\"s\")\ndoc.select(\"rect\", 200, 100, 100, 50)\ns.fill(#000000, opacity = 50)\ndoc.select(\"none\")\nm = s.silhouette()!\n[m.length < 10, m[0].length == 2 * m.length, abs(m[0][0] - .5) < .01]", "[true, true, true]"));
    CHECK(gives("k = s.silhouette(20)!\n[k.length, k[0].length]", "[10, 20]") && gives("k = s.silhouette(4, 9)!\n[k.length, k[0].length]", "[9, 4]"));
    CHECK(gives("e = Layer(\"e\")\ne.paint([[450, 300]], size = 100, shape = s.silhouette()!, color = #ff0000)\n[abs(e.width - 2 * e.height) < 6, e.width > 80]", "[true, true]"));
    CHECK(gives("[Layer(\"empty\").silhouette()!.length]", "[0]"));
    /* and as curves */
    CHECK(gives("o = s.outline()!\n[o.length > 10, Layer(\"empty\").outline()! == \"\"]", "[true, true]"));
    CHECK(gives("v = Layer(\"v\")\nv.paint([[450, 300]], size = 100, shape = o, color = #ff0000)\n[abs(v.width - 2 * v.height) < 6, v.width > 80]", "[true, true]"));
    CHECK(gives("t = Layer(\"t\")\nt.paint([[300, 300]], size = 200, shape = \"M0 0H10V10H0Z M3 3V7H7V3Z\", color = #ff0000)\n[t.width == t.height, t.width > 130]", "[true, true]"));
    CHECK(fails("v.paint([[1, 1]], shape = \"M0 0\")", "script.arguments", 1));
}

static void texts(void)
{
    CHECK(gives("t = Text('Hola', size = doc.height / 10, color = #ff0000, x = 10, y = 20)\n[t.kind, t.size, t.x, t.y, t.color]", "[text, 40, 10, 20, #ff0000]"));
    CHECK(gives("w = t.width!\nt.text = 'Hola, hola'\nt.width > 1.5 * w", "true") && gives("doc.height = 600\nt.size", "60"));
    /* always in the middle, whatever it says and however big it is */
    CHECK(gives("t.x = (doc.width - t.width) / 2\nabs(t.x + t.width / 2 - doc.width / 2) < 1", "true"));
    CHECK(gives("doc.param('title', 'A much longer title')\nt.text = title\nabs(t.x + t.width / 2 - doc.width / 2) < 1", "true"));
    CHECK(project_current()->rules->param.n == 1 && gives("title = 'No'\n[t.text, abs(t.x + t.width / 2 - doc.width / 2) < 1]", "[No, true]"));
    CHECK(fails("t.size = t.width / 4", "script.cycle", 1) && fails("t.font = 'There is no such font'", "script.no.font", 1));
    CHECK(gives("t.color = mix(#000000, #ffffff, .5)\nt.color.red = 255\nt.color", "#ff8080"));
}

/* A template: the picture is a parameter, and a colour comes out of it. */
static void pictures(void)
{
    char red[MAX_PATH], blue[MAX_PATH], iro[MAX_PATH], png[MAX_PATH], text[2000], set[MAX_PATH + 40];
    wchar_t w[MAX_PATH];
    int missing, width, height;
    double dpi;
    const char *why;
    ScriptError e = { 0 };
    GetTempPathW(MAX_PATH, w);
    char *temp = wide_to_utf8(w);
    for (char *c = temp; *c; c++) if (*c == '\\') *c = '/';
    unsigned long me = GetCurrentProcessId();
    snprintf(red, sizeof red, "%siro_red_%lu.png", temp, me);
    snprintf(blue, sizeof blue, "%siro_blue_%lu.png", temp, me);
    snprintf(iro, sizeof iro, "%siro_template_%lu.iro", temp, me);
    snprintf(png, sizeof png, "%siro_made_%lu.png", temp, me);
    mem_free(temp);
    open_new();
    snprintf(text, sizeof text, "a = Canvas('r', 60, 40)\na.active.fill(#cc2010)\na.export('%s')\nb = Canvas('b', 50, 100)\nb.active.fill(#1030c0)\n"
        "b.select('rect', 0, 0, 50, 10)\nb.active.fill(#e0e0e0)\nb.export('%s')", red, blue);
    CHECK(gives(text, ""));
    open_new();
    snprintf(text, sizeof text, "doc.param('photo', '%s')\np = Image(photo)\np.effect('halo', points = [[0, 0, p.palette[0]], [1, 0, p.palette[0], 0]])\nback = Layer('back', index = 0)\n"
        "back.fill(#ffffff)\nt = Text('x', color = complement(p.palette[0]))\n[p.width, p.height, p.palette[0], p.effects[0].points[0][2]]", red);
    CHECK(gives(text, "[60, 40, #cc2010, #cc2010]") && project_current()->res.n >= 1);
    snprintf(text, sizeof text, "photo = '%s'\n[abs(p.height - 40) <= 2, p.x + p.width / 2, p.palette[0], p.effects[0].points[0][2], p.palette.length]", blue);
    CHECK(gives(text, "[true, 300, #1030c0, #1030c0, 2]") && at(300, 215) == 0x1030C0);
    u32 n = paint_changes();
    CHECK(gives("p.path == photo", "false") && gives("doc.width", "600") && paint_changes() == n);      /* one with \\ and the other with / */
    CHECK(fails("photo = 'C:/there/is/none.png'", last.e.why, 1) && gives("p.palette[0]", "#1030c0"));
    undo();
    CHECK(gives("p.palette[0]", "#cc2010"));
    Project *f = project_freeze(project_current());
    CHECK(project_save(f, iro, &missing));
    project_free(f);
    paint_stop();
    session_end();
    snprintf(set, sizeof set, "photo = '%s'", blue);
    CHECK(!session_export(iro, (const char *const[]){ set }, 1, png, &e));
    Project *p = project_new("See", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("One", 600, 400, 0, "Base"), 0);
    paint_start(&(PaintEvents){ changed, refused });
    paint_open(p);
    sync();
    CHECK(placed_load(png, &width, &height, &dpi, &why) && width == 600);
    placed_forget();
    snprintf(text, sizeof text, "Image('%s')\ndoc.pixel(300, 215)", png);
    CHECK(gives(text, "#1030c0"));
    const char *all[] = { red, blue, iro, png };
    for (int i = 0; i < COUNT(all); i++) { wchar_t *u = utf8_to_wide(all[i]); DeleteFileW(u); mem_free(u); }
}

/* What a composition measures is asked for as anything else, and is of now after each change. */
static void looks(void)
{
    CHECK(gives("before = doc.index\npage = Canvas('look', 600, 400, paper = #ffffff)\npage.active = page.layers[-1]\nabs(doc.weight.lean_x) < .001", "true"));
    CHECK(gives("ink = Layer('ink')\nink.paint([[100, 100], [100, 300]], color = #c02020, size = 40)\n[doc.weight.left > 95, doc.weight.x < 130, doc.lines.firm > 80, doc.lines.meet]", "[true, true, true, none]"));
    CHECK(gives("[doc.colors.harmony, doc.colors.roles[0], doc.colors.palette.length, doc.colors.areas[0] > 90, doc.colors.warm]", "[one, neutral, 2, true, 100]"));
    CHECK(gives("ink.paint([[500, 100], [500, 300]], color = #c02020, size = 40)\nabs(doc.weight.lean_x) < 2", "true"));
    CHECK(gives("ink.visible = false\ndoc.colors.palette.length", "1"));
    CHECK(gives("page.delete()\ndoc.project.canvas = doc.canvases[before]", ""));
}

static void letters(void)
{
    CHECK(gives("word = Text('OLO', size = 100)\no = word.letter('O')\n[o.name, o.letter, o.all, word.letters.length, o.nodes.length > 7]", "[O, O, true, 1, true]"));
    CHECK(gives("n = o.nodes[0]\nn.x = .9\nn.out_x = n.x + .1\n[n.x, n.out_x]", "[0.9, 1]"));
    /* a node that follows something, and another that follows it */
    CHECK(gives("doc.param('k', .5)\nm = o.nodes[2]\nm.x = k\nm.in_y = m.x * 2\no.nodes[4].y = m.in_y - 1\n[m.x, m.in_y, o.nodes[4].y]", "[0.5, 1, 0]"));
    CHECK(gives("k = .25\n[m.x, m.in_y, o.nodes[4].y]", "[0.25, 0.5, -0.5]"));
    undo();
    CHECK(gives("[m.x, m.in_y, o.nodes[4].y]", "[0.5, 1, 0]"));
    /* what is around it moves with its width */
    CHECK(gives("w = word.width!\no.advance = o.advance! + 1\nabs(word.width - w - 100) < 2", "true"));
    CHECK(gives("p = word.letter('O')\n[p.name, p.all, word.letters.length]", "[O 2, false, 2]"));
    CHECK(gives("word.wear(2, p)\nword.wear(0, none)\np.path = 'M0 0H1V-1H0Z'\n[p.nodes.length, p.path]", "[4, M0 0L1 0L1 -1L0 -1Z]"));
    CHECK(gives("word.wear([0, -1], o)\np.all = true\np.split(0, .5)\np.circle(.5, -.5, .1)\n[p.nodes.length, p.nodes[1].x, o.all]", "[9, 0.5, false]"));
    CHECK(gives("p.nodes[1].delete()\np.nodes[0].smooth = true\n[p.nodes.length, p.nodes[0].smooth]", "[8, true]"));
    CHECK(fails("word.wear(1, o)", "script.arguments", 1) && fails("word.wear(9, o)", "script.index", 1) && fails("word.letter('')", "script.arguments", 1) && fails("o.nodes[0].x = o.nodes[0].x", "script.cycle", 1));
    CHECK(gives("o.delete()\np.delete()\nt.letters.length", "0"));
    /* what a formula spoke of is gone: its value stays */
    CHECK(gives("a = word.letter('L')\nword.letters['L'].nodes[1].x = doc.width / 1200\na.nodes[1].x == doc.width / 1200", "true"));
    CHECK(gives("word.delete()\ndoc.forget('k')", ""));
}

static void files(void)
{
    char path[MAX_PATH], png[MAX_PATH], *temp;
    wchar_t w[MAX_PATH];
    int missing;
    const char *why;
    ScriptError e = { 0 };
    GetTempPathW(MAX_PATH, w);
    temp = wide_to_utf8(w);
    snprintf(path, sizeof path, "%siro_program_test_%lu.iro", temp, GetCurrentProcessId());
    snprintf(png, sizeof png, "%siro_program_test_%lu.png", temp, GetCurrentProcessId());
    mem_free(temp);
    CHECK(gives("e = t.effect('blur', radius = doc.width / 100)\ng = Group('of t', [t])\nt.opacity = doc.guides.length * 10\nq2 = Guide('free', angle = 30, y = doc.height / 3)\nz = Guide('up', x = t.x)", ""));
    int binds = project_current()->rules->bind.n;
    Project *f = project_freeze(project_current());
    CHECK(project_save(f, path, &missing));
    project_free(f);
    Project *p = project_load(path, &why);
    CHECK(p && p->rules && p->rules->bind.n == binds && p->rules->param.n == 1);
    paint_open(p);
    sync();
    CHECK(gives("t = doc.layers[-1]\n[t.text, t.effects[0].radius == doc.width / 100]", "[No, true]"));
    CHECK(gives("title = 'Longer again'\ndoc.width = 1200\n[t.text, t.effects[0].radius, abs(t.x + t.width / 2 - 600) < 1, abs(doc.guides['up'].x - t.x) < .01]", "[Longer again, 12, true, true]"));
    CHECK(gives("doc.height = 900\n[doc.guides['free'].y, t.size]", "[300, 90]"));
    /* a formula as it is read by somebody */
    StrBuf o = { 0 };
    const Rules *r = project_current()->rules;
    for (int i = 0; i < r->bind.n; i++) if (!strcmp(r->bind.v[i].prop, "text")) host_show(project_current(), r->bind.v[i].formula, &o);
    CHECK(o.n && !strcmp(o.s, "title"));
    sb_free(&o);
    /* a template, without opening it */
    drawings();
    parts();
    as_long();
    paint_stop();
    session_end();
    static const char *const set[] = { "title = \"By itself\"", "doc.width = 320" };
    CHECK(!session_export(path, set, 2, png, &e));
    int width = 0, height = 0;
    double dpi;
    CHECK(placed_load(png, &width, &height, &dpi, &why) && width == 320 && height == 600);
    placed_forget();
    CHECK(session_export(path, (const char *const[]){ "titel" }, 1, png, &e) && !strcmp(e.why, "script.unknown"));
    CHECK(session_export(path, (const char *const[]){ "titel = 1" }, 1, png, &e) && !strcmp(e.why, "script.unknown") && !strcmp(e.what, "titel"));
    CHECK(!session_export(path, (const char *const[]){ "d1 = 12" }, 1, png, &e));
    wchar_t *a = utf8_to_wide(path), *b = utf8_to_wide(png);
    DeleteFileW(b);
    DeleteFileW(a);
    mem_free(a);
    mem_free(b);
}

/* What the documentation says, as it says it: each of its programs, over a new project. */
static void documented(void)
{
    size_t n;
    char *all = fs_read("docs/scripting.md", &n);
    int found = 0;
    CHECK(all != NULL);
    for (char *s = all; s && (s = strstr(s, "```iro\n")) != NULL;) {
        char *from = s + 7, *to = strstr(from, "```");
        *to = 0;
        open_new();
        memset(&last, 0, sizeof last);
        session_run(from, ended, NULL);
        sync();
        CHECK(last.ok);
        if (!last.ok) printf("documented: %s %s in %d of\n%s\n", last.e.why, last.e.what, last.e.line, from);
        s = to + 3;
        found++;
    }
    CHECK(found == 9);
    mem_free(all);
}

static void none(void) { }

int main(void)
{
    jobs_start(none);
    thread_register_current("Interface");
    session_start();
    paint_start(&(PaintEvents){ changed, refused });
    CHECK(fails("doc.width", "script.no.project", 1) && gives("1 + 1", "2"));
    open_new();
    example();
    all_or_nothing();
    documented();
    pictures();
    references();
    shapes();
    ways();
    open_new();
    tools();
    texts();
    letters();
    looks();
    files();
    jobs_stop();
    return REPORT("program");
}
