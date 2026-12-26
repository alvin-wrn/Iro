/* What is painted on the letters of a text goes with them, whatever is done to it. */
#include "core/base64.h"
#include "core/editing.h"
#include "core/str.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "files/project_file.h"
#include "fx/fx.h"
#include "jobs/jobs.h"
#include "media/fonts.h"
#include "media/media.h"
#include "media/typeset.h"
#include "platform/clock.h"
#include "platform/fs.h"
#include "test.h"

#define ARIAL "C:\\Windows\\Fonts\\arial.ttf"
#define TIMES "C:\\Windows\\Fonts\\times.ttf"
#define RED 0xFFFF0000u

static void nothing(void) { }
static void changed(bool structure) { (void)structure; }
static const char *why_not;
static void refused(const char *why) { why_not = why; }
static const Canvas *now(void) { paint_wait(); jobs_drain_ui(); return project_canvas(); }
static const Layer *top(void) { return canvas_layer(now()); }
static u32 pixel(const Store *s, int x, int y) { const Block *b = store_get(s, x >> 8, y >> 8); return b ? b->px[(y & 255) * TILE + (x & 255)] : 0; }

static int apart(const Store *a, const Store *b)
{
    int most = 0;
    for (int y = 0; y < now()->h; y++) for (int x = 0; x < now()->w; x++) {
        u32 p = pixel(a, x, y), q = pixel(b, x, y);
        for (int k = 0; p != q && k < 32; k += 8) most = imax(most, abs((int)(p >> k & 255) - (int)(q >> k & 255)));
    }
    return most;
}

/* Of the red ones: how many, and where they are in the middle. */
static int reds(const Store *s, double *cx)
{
    int n = 0;
    double x_ = 0;
    for (int y = 0; y < now()->h; y++) for (int x = 0; x < now()->w; x++) {
        u32 p = pixel(s, x, y);
        if (p >> 24 > 128 && (p >> 16 & 255) > 128 && (p & 0xFFFF) == 0) { n++; x_ += x + .5; }
    }
    *cx = n ? x_ / n : 0;
    return n;
}

static u32 id;

static void say(const char *s, double size, const char *font)
{
    Origin o = { .kind = ORIGIN_TEXT, .m = { 1, 0, 100, 0, 1, 300 }, .size = size, .color = 0xFF000000, .family = "Arial", .style = "Regular" };
    Edit e = { .kind = EDIT_LAYER_ORIGIN, .layer = id, .origin = origin_new(&o, s) };
    str_copy(e.path, sizeof e.path, font);
    edit_do(e);
}

/* The same as if it were made again. */
static int remade(void)
{
    const Layer *l = top();
    Store *s = media_draw(project_current(), l->origin, now()->tw, now()->th);
    int d = s ? apart(s, l->store) : 999;
    store_free(s);
    return d;
}

static double letter_x(const char *text, int at, double size)
{
    Typeface *f = typeface_get(ARIAL, 0);
    Origin o = { .kind = ORIGIN_TEXT, .size = size, .text = (char *)(intptr_t)text };
    Typeset t;
    const Font *font = typeface_font(f);
    typeset(&font, 1, &o, &t);
    double x = (t.caret[at] + t.caret[at + 1]) / 2 + 100;
    typeset_free(&t);
    typeface_free(f);
    return x;
}

static void stroke(double x0, double x1, float y, float size, float opacity, bool erase)
{
    Brush b = { .size = size, .hardness = .8f, .opacity = opacity, .flow = 1, .spacing = .1f, .color = RED, .erase = erase };
    paint_begin(&b);
    paint_to((float)x0, y);
    paint_to((float)x1, y);
    paint_end();
}

static void letters(void)
{
    Project *p = project_new("p", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("c", 1400, 600, 0xFFFFFFFF, "a"), 0);
    paint_open(p);
    id = doc_new_id();
    say("Hola mundo", 160, ARIAL);
    Store *plain = store_copy(top()->store);
    double cx, x = letter_x("Hola mundo", 1, 160);
    /* on the o */
    stroke(x - 10, x + 10, 270, 24, 1, false);
    CHECK(top()->origin && top()->origin->touches == 1 && top()->origin->touch[0].at == 1);
    int n = reds(top()->store, &cx);
    CHECK(n > 500 && fabs(cx - x) < 1 && remade() <= 2);
    /* one more there is the same one */
    stroke(x - 10, x + 10, 290, 10, .5f, false);
    CHECK(top()->origin->touches == 1 && remade() <= 3);
    paint_undo();
    paint_undo();
    CHECK(!top()->origin->touches && apart(plain, top()->store) == 0);
    paint_redo();
    CHECK(top()->origin->touches == 1 && reds(top()->store, &cx) == n);

    /* written before it, it moves; and what is new comes clean */
    say("Hoola mundo", 160, ARIAL);
    CHECK(top()->origin->touches == 1);
    paint_undo();
    say("Hey, Hola mundo", 160, ARIAL);
    CHECK(top()->origin->touches == 1 && top()->origin->touch[0].at == 6);
    CHECK(abs(reds(top()->store, &cx) - n) < n / 20 && fabs(cx - letter_x("Hey, Hola mundo", 6, 160)) < 1);
    /* twice as big */
    say("Hey, Hola mundo", 80, ARIAL);
    CHECK(abs(reds(top()->store, &cx) * 4 - n) < n / 8 && fabs(cx - letter_x("Hey, Hola mundo", 6, 80)) < 1);
    /* in another font it is still there, over that letter */
    say("Hey, Hola mundo", 160, TIMES);
    CHECK(top()->origin->touches == 1 && reds(top()->store, &cx) > n / 2);
    /* and without the letter, nothing is left of it */
    say("H la mundo", 160, ARIAL);
    CHECK(!top()->origin->touches && !reds(top()->store, &cx));
    say("Hola mundo", 160, ARIAL);
    CHECK(apart(plain, top()->store) == 0);

    /* across all of them, erased in part, and seen through effects */
    stroke(60, 1100, 250, 60, 1, false);
    CHECK(top()->origin->touches == 9 && remade() <= 2);
    stroke(200, 900, 250, 16, .7f, true);
    CHECK(top()->origin->touches == 9 && remade() <= 3);
    Effects *e = effects_new(NULL);
    e->v[e->n++] = fx_usual(FX_HALO);
    edit_do((Edit){ .kind = EDIT_LAYER_EFFECTS, .fx = e });
    stroke(200, 300, 330, 30, 1, false);
    Store *s = fx_render(top()->store, top()->fx, now()->tw, now()->th, NULL);
    CHECK(apart(s, top()->shown) <= 1);
    store_free(s);

    /* to the disk and back */
    char path[MAX_PATH + 40];
    const char *why;
    int missing;
    GetTempPathA(MAX_PATH, path);
    snprintf(path + strlen(path), 40, "iro_touch_%lu.iro", GetCurrentProcessId());
    CHECK(project_save(project_current(), path, &missing));
    Project *q = project_load(path, &why);
    CHECK(q != NULL);
    if (q) {
        const Layer *l = canvas_layer(q->canvas.v[0]);
        CHECK(l->origin && l->origin->touches == top()->origin->touches);
        s = media_draw(q, l->origin, now()->tw, now()->th);
        CHECK(s && apart(s, l->store) <= 3);
        store_free(s);
        project_free(q);
    }
    fs_remove(path);

    /* no seams between letters, at any size */
    edit_do((Edit){ .kind = EDIT_LAYER_EFFECTS });
    edit_do((Edit){ .kind = EDIT_LAYER_UNTOUCH });
    CHECK(!top()->origin->touches && apart(plain, top()->store) == 0);
    stroke(60, 1100, 250, 60, 1, false);
    static const double sizes[] = { 131.7, 97.3, 201.1 };
    for (int i = 0; i < COUNT(sizes); i++) {
        say("Hola mundo", sizes[i], ARIAL);
        double k = sizes[i] / 160, from = 100 - 20 * k, to = 100 + 900 * k;
        int bad_ = 0;
        for (int px = (int)from; px < to; px++) if (pixel(top()->store, px, (int)(300 - 50 * k)) != RED) bad_++;
        CHECK(bad_ == 0);
    }
    /* turned */
    say("Hola mundo", 160, ARIAL);
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .m = { 7, 1, 1 }, .b = 1 });
    CHECK(top()->origin->touches == 9 && reds(top()->store, &cx) > 40000);
    /* twins do not take it, but keep their own */
    u32 first = id;
    id = doc_new_id();
    say("Hola mundo", 60, ARIAL);
    edit_do((Edit){ .kind = EDIT_LAYER_TWIN, .layer = id, .a = (int)first });
    CHECK(!top()->origin->touches);
    say("Hola, mundo", 60, ARIAL);
    const Canvas *c = now();
    const Origin *o = c->layer.v[canvas_find_layer(c, first)].origin;
    CHECK(!strcmp(o->text, "Hola, mundo") && o->touches == 9 && o->touch[8].at == 10);
    /* nothing to paint on */
    say(" ", 60, ARIAL);
    why_not = NULL;
    stroke(100, 200, 100, 20, 1, false);
    now();
    CHECK(why_not && !strcmp(why_not, "layer.text.lost"));
    store_free(plain);
}

/* The text being written knows which letters were there. */
static void writing(void)
{
    Editing e = { 0 };
    editing_begin(&e, "abcabc");
    editing_put(&e, 1, 0);                      /* the first a and the second, by themselves */
    editing_next(&e);
    CHECK(e.c.n == 2);
    editing_insert(&e, "xy");
    CHECK(!strcmp(e.s, "xybcxybc") && e.who[0] == -1 && e.who[1] == -1 && e.who[2] == 1 && e.who[3] == 2 && e.who[4] == -1 && e.who[6] == 4 && e.who[7] == 5);
    editing_undo(&e);
    CHECK(e.who[0] == 0 && e.who[5] == 5);
    editing_put(&e, 0, 1);
    editing_insert(&e, "");
    editing_put(&e, 0, 0);
    editing_insert(&e, "a");                    /* it looks the same, but it is a new one */
    CHECK(!strcmp(e.s, "abcabc") && e.who[0] == -1 && e.who[1] == 1);
    editing_undo(&e);
    editing_undo(&e);
    editing_redo(&e);
    CHECK(!strcmp(e.s, "bcabc") && e.who[0] == 1);
    editing_end(&e);
    u8 data[300];
    for (int i = 0; i < 300; i++) data[i] = (u8)(i * 73);
    for (size_t n = 0; n < 300; n += n < 6 ? 1 : 49) {
        size_t m = 999;
        char *s = base64_of(data, n);
        u8 *b = base64_read(s, &m);
        CHECK(b && m == n && !memcmp(b, data, n));
        mem_free(b);
        mem_free(s);
    }
    size_t m;
    CHECK(!base64_read("abc", &m) && !base64_read("ab=c", &m) && !base64_read("a===", &m) && !base64_read("ab*d", &m) && !base64_read("ab==abcd", &m));
}

int main(void)
{
    jobs_start(nothing);
    paint_start(&(PaintEvents){ changed, refused });
    writing();
    if (fs_exists(ARIAL) && fs_exists(TIMES)) letters();
    else printf("touch    no Arial or Times here: letters are not looked at\n");
    paint_open(NULL);
    now();
    paint_stop();
    fonts_stop();
    jobs_stop();
    return REPORT("touch");
}
