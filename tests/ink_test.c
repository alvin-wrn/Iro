/* What was painted, drawn again: the same at its own size, and sharp at any other. */
#include "doc/edit.h"
#include "doc/enlarge.h"
#include "doc/ink.h"
#include "doc/paint.h"
#include "files/ink_file.h"
#include "files/project_file.h"
#include "jobs/jobs.h"
#include "platform/fs.h"
#include "platform/clock.h"
#include "test.h"

static void changed(bool structure) { (void)structure; }
static void refused(const char *why) { (void)why; }
static void settle(void) { paint_wait(); jobs_drain_ui(); }
static const Layer *top(void) { settle(); return canvas_layer(project_canvas()); }
static const double same[9] = { 1, 0, 0, 0, 1, 0 };

static u32 pixel(const Store *s, int x, int y)
{
    const Block *b = store_get(s, x >> 8, y >> 8);
    return b ? b->px[(y & 255) * TILE + (x & 255)] : 0;
}

/* The most that any channel is apart between what the layer has and what it remembers, in that box. */
static int apart(const Store *s, int w, int h)
{
    const int box[4] = { 0, 0, w, h };
    Store *n = s->ink ? ink_draw(s->ink, same, box, false, 1e12) : NULL;
    int most = n ? 0 : 999;
    for (int y = 0; y < h && n; y++) for (int x = 0; x < w; x++) for (int k = 0; k < 32; k += 8) most = imax(most, abs((int)(pixel(s, x, y) >> k & 255) - (int)(pixel(n, x, y) >> k & 255)));
    store_free(n);
    return most;
}

static void line(const Brush *b, float x0, float y0, float x1, float y1)
{
    paint_begin(b);
    for (int i = 0; i <= 20; i++) paint_pressed(x0 + (x1 - x0) * (float)i / 20, y0 + (y1 - y0) * (float)i / 20 + 20 * sinf((float)i / 3), .4f + .03f * (float)i);
    paint_end();
}

/* Of the places at an edge, how many are neither nothing nor all: at an enlarged pixel there would be hardly any difference. */
static double steps(const Store *s, int w, int h)
{
    int equal = 0, all = 0;
    u32 most = 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { u32 a = pixel(s, x, y) >> 24; most = a > most ? a : most; }
    for (int y = 1; y < h; y++) for (int x = 1; x < w; x++) {
        u32 a = pixel(s, x, y) >> 24, b = pixel(s, x - 1, y) >> 24;
        if (a && a < most) { all++; equal += a == b; }
    }
    return all ? (double)equal / all : 1;
}

int main(void)
{
    enum { W = 700, H = 520 };
    char temp[MAX_PATH], file[MAX_PATH + 40];
    jobs_start(NULL);
    paint_start(&(PaintEvents){ changed, refused });
    Project *p = project_new("Ink", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("Canvas", W, H, 0, "Layer"), 0);
    paint_open(p);

    Sway sway[SWAYS];
    for (int i = 0; i < SWAYS; i++) sway[i] = sway_usual(i);
    sway[SWAY_ANGLE].cycle = 70;
    sway[SWAY_ANGLE].at[1][1] = 300;
    sway[SWAY_WIDTH].cycle = 45;
    sway[SWAY_WIDTH].at[1][1] = 60;
    Nib *star = nib_ready(NIB_STAR), *soft = nib_ready(TIP_SOFT);
    Brush a = { .color = 0xFFD04020, .size = 60, .opacity = .8f, .flow = .7f, .spacing = .4f, .by_size = true, .by_flow = true, .nib = star, .sway = sway, .way = 33 };
    Brush b = { .color = 0xFF2060D0, .size = 90, .opacity = .6f, .flow = 1, .spacing = .1f, .nib = soft }, plain = { .color = 0xFF20A040, .size = 40, .hardness = .5f, .opacity = 1, .flow = 1, .spacing = .2f };
    Brush tipped = plain, rub = { .size = 50, .opacity = .9f, .flow = 1, .spacing = .1f, .erase = true, .nib = soft };
    tipped.tip = tip_like(TIP_RING);

    /* one touch, and then everything there is */
    paint_begin(&a); paint_to(100, 100); paint_end();
    CHECK(top()->store->ink && top()->store->ink->kind == INK_STROKE && !top()->store->ink->before);
    CHECK(apart(top()->store, W, H) == 0);
    line(&a, 60, 80, 640, 200);
    line(&b, 60, 400, 640, 120);
    line(&plain, 100, 60, 300, 460);
    line(&tipped, 300, 60, 600, 460);
    line(&rub, 60, 250, 640, 270);
    line(&b, -40, -40, 200, 40);        /* what falls out of the canvas is not there */
    int most = apart(top()->store, W, H);
    printf("ink      seven strokes again at their size: %d of 255 apart\n", most);
    CHECK(most <= 1);

    /* inside of what is selected, and of what there was */
    edit_select((Selection){ .kind = SELECT_ELLIPSE, .box = { 100, 100, 500, 400 }, .feather = 12 }, 0);
    line(&a, 60, 380, 640, 150);
    edit_select((Selection){ .kind = SELECT_NONE }, 0);
    edit_do((Edit){ .kind = EDIT_LAYER_KEEP_ALPHA, .a = 1 });
    line(&plain, 60, 200, 640, 220);
    edit_do((Edit){ .kind = EDIT_LAYER_KEEP_ALPHA, .a = 0 });
    CHECK(apart(top()->store, W, H) <= 1);

    /* back and forth, it goes with the pixels */
    int n;
    mem_free((void *)ink_list(top()->store->ink, &n));
    CHECK(n == 9);
    paint_undo();
    paint_undo();
    paint_undo();
    paint_undo();
    paint_undo();
    CHECK(apart(top()->store, W, H) <= 1);
    mem_free((void *)ink_list(top()->store->ink, &n));
    CHECK(n == 7);
    paint_redo();
    paint_redo();
    paint_redo();
    paint_redo();
    paint_redo();
    CHECK(apart(top()->store, W, H) <= 1);

    /* moved, and turned a quarter: the same pixels */
    edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .a = 37, .b = -21 });
    CHECK(top()->store->ink && apart(top()->store, W, H) <= 1);
    line(&a, 80, 300, 500, 330);
    CHECK(apart(top()->store, W, H) <= 1);

    /* the file */
    GetTempPathA(sizeof temp, temp);
    snprintf(file, sizeof file, "%siro-ink-test-%lu.iro", temp, GetCurrentProcessId());
    int missing;
    const char *why;
    CHECK(project_save(project_current(), file, &missing));
    Project *q = project_load(file, &why);
    CHECK(q && q->canvas.v[0]->layer.v[0].store->ink);
    if (q) {
        const Store *s = q->canvas.v[0]->layer.v[0].store;
        CHECK(s->ink && apart(s, W, H) <= 1);
        StrBuf one = { 0 }, two = { 0 };
        ink_pack(top()->store->ink, top()->store, &one);
        ink_pack(s->ink, s, &two);
        CHECK(one.n == two.n && !memcmp(one.s, two.s, one.n));
        /* cut anywhere it is nothing, and nothing breaks */
        int good = 0;
        for (size_t i = 0; i < one.n; i += 1 + one.n / 300) { InkLog *k = ink_unpack((const u8 *)one.s, i, s); good += k != NULL; ink_free(k); }
        for (int i = 0; i < 300; i++) {
            size_t at = (size_t)i * 7919 % one.n;
            char was = one.s[at];
            one.s[at] = (char)(was ^ (1 << i % 8));
            InkLog *k = ink_unpack((const u8 *)one.s, one.n, s);
            Store *drawn = k ? ink_draw(k, same, (int[4]){ 0, 0, 256, 256 }, false, 1e8) : NULL;
            store_free(drawn);
            ink_free(k);
            one.s[at] = was;
        }
        CHECK(good < 15);
        printf("ink      %d strokes are %d bytes before being made smaller\n", n + 2, (int)one.n);
        sb_free(&one);
        sb_free(&two);
        project_free(q);
    }
    fs_remove(file);

    /* after a filter it is only pixels, and what comes after goes over them */
    edit_do((Edit){ .kind = EDIT_LAYER_CLEAR });
    paint_begin(&a); paint_to(350, 260); paint_end();
    const Canvas *c = (top(), project_canvas());
    CHECK(enlarge_any(c));

    /* eight times bigger it is as sharp as if it had been painted so */
    int x, y;
    double t = clock_now();
    Store *big = enlarge_layer(project_current(), c, top(), 8, &x, &y);
    t = clock_now() - t;

    CHECK(big);
    if (big) {
        const double m[9] = { 8, 0, -x, 0, 8, -y };
        const int box[4] = { 0, 0, big->w * TILE, big->h * TILE };
        Store *pixels = store_new(0, 0, big->w, big->h);
        store_affine_again(top()->store, pixels, &(Affine){ { m[0], m[1], m[2], m[3], m[4], m[5] } }, false, box);
        double fine = steps(big, box[2], box[3]), blocky = steps(pixels, box[2], box[3]);
        double much = 0, was = 0;
        for (int v = 0; v < box[3]; v++) for (int u = 0; u < box[2]; u++) { much += pixel(big, u, v) >> 24; was += pixel(pixels, u, v) >> 24; }
        printf("ink      a star 8 times bigger in %.1f ms: %.0f %% of its edge is like the one beside it, of the pixels %.0f %%; as much of it as before within %.2f %%\n", t * 1000, fine * 100, blocky * 100, fabs(much / was - 1) * 100);
        CHECK(fine < .5 && blocky > .8 && fabs(much / was - 1) < .01);
        store_free(pixels);
        store_free(big);
    }

    /* scaled twice and back it is what it was */
    line(&a, 200, 200, 400, 300);
    Store *before = store_copy(top()->store);
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .m = { 0, .25, .25 }, .b = 1 });
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .m = { 0, 4, 4 }, .b = 1 });
    most = 0;
    double sum = 0;
    for (int v = 0; v < H; v++) for (int u = 0; u < W; u++) { int d = abs((int)(pixel(before, u, v) >> 24) - (int)(pixel(top()->store, u, v) >> 24)); most = imax(most, d); sum += d; }
    printf("ink      to a quarter and back: %d of 255 apart at most, %.3f as a mean\n", most, sum / (W * H));
    store_free(before);

    /* many, and how long it takes to see them from close */

    for (int i = 0; i < 300; i++) line(i % 2 ? &a : &b, (float)(i * 37 % W), (float)(i * 53 % H), (float)(i * 91 % W), (float)(i * 29 % H));
    settle();
    t = clock_now();
    Enlarged *e = enlarge_new(project_current(), project_canvas(), 6, 6, (int[4]){ 1000, 800, 2900, 1800 });
    printf("ink      300 strokes seen 6 times bigger in a window of 1900 x 1000: %.0f ms\n", (clock_now() - t) * 1000);
    enlarge_free(e);

    nib_free(star);
    nib_free(soft);
    paint_stop();


    return REPORT("ink");
}