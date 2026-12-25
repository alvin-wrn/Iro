/* Layers that come from a file: placed pictures and text. What they promise is that
   nothing is lost, in the project or on the way to the disk and back. */
#include "color/print.h"
#include "core/str.h"
#include "doc/compose.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "doc/transform.h"
#include "files/export.h"
#include "files/picture.h"
#include "files/project_file.h"
#include "jobs/jobs.h"
#include "media/fonts.h"
#include "media/media.h"
#include "platform/clipboard.h"
#include "platform/fs.h"
#include "test.h"

#define PW 700
#define PH 460

static char dir[MAX_PATH + 40];
static const char *file(const char *name) { static char s[4][400]; static int i; char *o = s[i = (i + 1) & 3]; snprintf(o, 400, "%s\\%s", dir, name); return o; }
static void nothing(void) { }
static void changed(bool structure) { (void)structure; }
static const char *why_not;
static void refused(const char *why) { why_not = why; }

static const Canvas *now(void) { paint_wait(); jobs_drain_ui(); return project_canvas(); }
static const Layer *top(void) { return canvas_layer(now()); }

static u32 expected(int x, int y) { return x / 50 % 3 == 2 && y / 40 % 2 ? 0 : 0xFF000000u | (u32)(x * 255 / PW) << 16 | (u32)(y * 255 / PH) << 8 | (u32)(x * y & 255); }
static u32 pixel(const Store *s, int x, int y) { const Block *b = store_get(s, x >> 8, y >> 8); return b ? b->px[(y & 255) * TILE + (x & 255)] : 0; }

static bool is_whole(const Store *s, int dx, int dy)
{
    for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++) if (pixel(s, x + dx, y + dy) != expected(x, y)) return false;
    return true;
}

static void make_picture(void)
{
    u32 *px = mem_alloc(PW * PH * 4);
    for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++) px[y * PW + x] = expected(x, y);
    Project *p = project_new("p", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("c", PW, PH, 0, "l"), 0);
    store_free(p->canvas.v[0]->layer.v[0].store);
    p->canvas.v[0]->layer.v[0].store = placed_from(px, PW, PH);
    CHECK(!export_canvas(p, 0, &(ExportOptions){ .format = FORMAT_PNG, .color = OUT_SRGB, .alpha = true }, file("foto.png")));
    /* and with four inks and their profile: it has to come back as it is seen */
    const char *why;
    Picture q;
    CHECK(!export_canvas(p, 0, &(ExportOptions){ .format = FORMAT_TIFF, .color = OUT_CMYK_COATED, .profile = true }, file("tinta.tif")));
    CHECK(picture_read_file(file("tinta.tif"), &q, &why) && q.w == PW && q.h == PH);
    double sum = 0;
    int n = 0;
    for (int y = 0; y < PH && q.px; y += 3) for (int x = 0; x < PW; x += 3, n += 3) {
        if (!expected(x, y)) continue;
        u32 a = q.px[y * PW + x], b = print_proof(PRINT_COATED, expected(x, y));
        for (int k = 0; k < 24; k += 8) sum += abs((int)(a >> k & 255) - (int)(b >> k & 255));
    }
    printf("media    four inks with their profile come back %.2f of 255 apart\n", sum / n);
    CHECK(sum / n < 3);
    picture_free(&q);
    /* the other spaces have to look the same once read */
    for (int c = OUT_P3; c <= OUT_ADOBE; c++) {
        CHECK(!export_canvas(p, 0, &(ExportOptions){ .format = FORMAT_PNG, .color = (OutColor)c, .alpha = true, .profile = true }, file("ancho.png")));
        CHECK(picture_read_file(file("ancho.png"), &q, &why));
        double apart = 0;               /* near black, eight bits of a wider space are not enough to be exact */
        for (int i = 0; i < PW * PH && q.px; i++) for (int k = 0; k < 32; k += 8) apart += abs((int)(q.px[i] >> k & 255) - (int)(px[i] >> k & 255));
        CHECK(q.px && apart / (PW * PH * 4) < .5);
        picture_free(&q);
    }
    fs_remove(file("ancho.png"));
    fs_remove(file("tinta.tif"));
    project_free(p);
    mem_free(px);
}

static void place(int x, int y)
{
    Origin o = { .kind = ORIGIN_IMAGE, .w = PW, .h = PH, .m = { 1, 0, x, 0, 1, y } };
    Edit e = { .kind = EDIT_LAYER_ORIGIN, .layer = doc_new_id(), .origin = origin_new(&o, NULL) };
    str_copy(e.path, sizeof e.path, file("foto.png"));
    edit_do(e);
}

static void pictures(void)
{
    place(-30, 20);
    const Layer *l = top();
    CHECK(now()->layer.n == 2 && l->origin && !strcmp(l->name, "foto") && project_current()->res.n == 1 && project_current()->res.v[0].kind == RES_IMAGE);
    CHECK(is_whole(l->store, -30, 20));
    /* there and back, by different steps */
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .b = 1, .m = { 0, .1, .1 } });
    CHECK(!is_whole(top()->store, -30, 20));
    int box[4];
    CHECK(store_bounds(top()->store, box) && box[2] - box[0] <= PW / 10 + 2);
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .b = 1, .m = { 37, 1, 1 } });
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .b = 1, .m = { -37, 1, 1 } });
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .b = 1, .m = { 0, 10, 10 } });
    l = top();
    CHECK(l->origin && fabs(l->origin->m[0] - 1) < .03 && fabs(l->origin->m[4] - 1) < .03);
    u64 apart = 0;                      /* turned about the middle of what is seen, so not at the same place to the hair */
    int dx = (int)floor(l->origin->m[2] + .5), dy = (int)floor(l->origin->m[5] + .5);
    for (int y = 60; y < 100; y++) for (int x = 210; x < 240; x++) apart += (u64)abs((int)(pixel(l->store, x + dx, y + dy) >> 16 & 255) - (int)(expected(x, y) >> 16 & 255));
    CHECK(apart / (40 * 30) <= 2);
    for (int i = 0; i < 4; i++) edit_do((Edit){ .kind = EDIT_LAYER_TURN, .a = TURN_RIGHT });
    CHECK(top()->origin != NULL);
    for (int i = 0; i < 8; i++) paint_undo();
    CHECK(is_whole(top()->store, -30, 20));
    /* the whole canvas turns, grows and comes back */
    edit_do((Edit){ .kind = EDIT_CANVAS_TURN, .a = TURN_RIGHT });
    edit_do((Edit){ .kind = EDIT_CANVAS_TURN, .a = TURN_LEFT });
    edit_do((Edit){ .kind = EDIT_CANVAS_SIZE, .a = 1300, .b = 900, .c = 50, .d = 60 });
    l = top();
    CHECK(is_whole(l->store, 20, 80) && l->origin->m[2] == 20 && l->origin->m[5] == 80 && l->origin->m[0] == 1);
    edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .a = 7, .b = -9 });
    CHECK(is_whole(top()->store, 27, 71) && top()->origin->m[2] == 27);
    /* it is not painted on, until it is pixels */
    why_not = NULL;
    const Brush b = { 0xFFFF0000, 30, 1, 1, 1, .1f, false };
    paint_begin(&b); paint_to(300, 300); paint_end();
    CHECK(is_whole(top()->store, 27, 71) && why_not && !strcmp(why_not, "layer.is.image"));
    edit_do((Edit){ .kind = EDIT_LAYER_RASTER });
    CHECK(!top()->origin && project_current()->res.n == 0);         /* nobody uses its file any more */
    paint_begin(&b); paint_to(300, 300); paint_end();
    CHECK(!is_whole(top()->store, 27, 71));
    paint_undo(); paint_undo();
    CHECK(top()->origin && project_current()->res.n == 1);
}

static Project *copy;
static volatile LONG frozen;
static void keep(Project *p, void *user) { (void)user; copy = p; InterlockedIncrement(&frozen); }

/* Saved in each way and opened again, the picture is still there to be made again. */
static void disk(void)
{
    const char *const to[MEDIA_COUNT] = { "a.iro", "carpeta\\b.iro", "c.irop" };
    fs_mkdirs(file("carpeta"));
    for (int m = 0; m < MEDIA_COUNT; m++) {
        const char *why;
        int missing = -1;
        edit_do((Edit){ .kind = EDIT_PROJECT, .a = CM_RGB, .c = UNIT_PX, .d = m + 1 });
        now();
        frozen = 0;
        paint_freeze(keep, NULL);
        while (!frozen) Sleep(1);
        CHECK(project_save(copy, file(to[m]), &missing) && missing == 0);
        project_free(copy);
        placed_forget();
        if (m) MoveFileA(file("foto.png"), file("otra.png"));       /* the one it had is not needed */
        Project *p = project_load(file(to[m]), &why);
        CHECK(p != NULL);
        if (p) {
            const Canvas *c = p->canvas.v[0];
            const Layer *l = canvas_layer(c);
            CHECK(l->origin && l->origin->m[2] == 27 && l->origin->w == PW && p->res.n == 1 && p->res.v[0].by_itself && is_whole(l->store, 27, 71));
            Store *s = l->origin ? media_draw(p, l->origin, c->tw, c->th) : NULL;
            CHECK(s && is_whole(s, 27, 71));
            store_free(s);
        }
        project_free(p);
        placed_forget();
        if (m) MoveFileA(file("otra.png"), file("foto.png"));
        fs_remove(file(to[m]));
    }
    fs_remove(file("carpeta\\images\\foto.png"));
    fs_remove_empty_dir(file("carpeta\\images"));
    fs_remove_empty_dir(file("carpeta"));
}

/* ---- text ---- */

static u64 ink(const Store *s) { u64 n = 0; for (int i = 0; i < s->w * s->h; i++) if (s->at[i]) for (int k = 0; k < TILE * TILE; k++) n += s->at[i]->px[k] >> 24; return n; }

static bool same(const Store *a, const Store *b)
{
    for (int y = 0; y < 900; y++) for (int x = 0; x < 1300; x++) if (pixel(a, x, y) != pixel(b, x, y)) return false;
    return true;
}

static void text(void)
{
    char font[400];
    GetWindowsDirectoryA(font, 300);
    strcat(font, "\\Fonts\\arial.ttf");
    char words[] = "Hola\nIro AV";
    Origin o = { .kind = ORIGIN_TEXT, .m = { 1, 0, 100, 0, 1, 200 }, .size = 80, .color = 0xFF3060C0, .text = words, .family = "Arial", .style = "Regular" };
    int was = now()->layer.n;
    u32 id = doc_new_id(), gesture = 0xC0000000u | doc_new_id();
    /* letter by letter, and all of it one step back */
    for (int i = 1; words[i - 1]; i++) {
        char part[20] = { 0 };
        memcpy(part, words, (size_t)i);
        Edit e = { .kind = EDIT_LAYER_ORIGIN, .layer = id, .origin = origin_new(&o, part), .gesture = gesture };
        str_copy(e.path, sizeof e.path, font);
        edit_do(e);
    }
    const Layer *l = top();
    CHECK(now()->layer.n == was + 1 && l->id == id && !strcmp(l->name, "Hola") && l->origin && !strcmp(l->origin->text, words) && project_current()->res.n == 2 && !strcmp(l->origin->res, "arial.ttf"));
    int box[4];
    CHECK(store_bounds(l->store, box) && box[0] >= 100 && box[0] < 112 && box[1] > 135 && box[1] < 150 && box[3] >= 291 && box[3] < 294);
    u64 one = ink(l->store);
    u32 dark = 0;
    for (int x = 100; x < 130; x++) if (pixel(l->store, x, 180) >> 24 == 255) dark = pixel(l->store, x, 180);
    CHECK(dark == 0xFF3060C0);
    /* bigger it is drawn again, as sharp as if it had been written so */
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .b = 1, .m = { 0, 3, 3 } });
    l = top();
    Origin big = *l->origin;
    big.size = 240;
    for (int i = 0; i < 6; i++) if (i % 3 != 2) big.m[i] = i == 0 || i == 4;
    Store *s = media_draw(project_current(), &big, now()->tw, now()->th);
    int apart = 0;
    for (int y = 0; s && y < 900; y++) for (int x = 0; x < 1300; x++) apart = imax(apart, abs((int)(pixel(s, x, y) >> 24) - (int)(pixel(l->store, x, y) >> 24)));
    CHECK(s && apart <= 2);
    store_free(s);
    paint_undo();
    CHECK(ink(top()->store) == one);
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .b = 1, .m = { 90, 1, 1 } });
    CHECK(top()->origin && fabs((double)ink(top()->store) - (double)one) < (double)one * .002);
    paint_undo();
    /* in perspective, and painted on: it is what is seen when all of it, drawn much bigger, goes there; and it is still a text */
    {
        const Origin *o0 = top()->origin;
        double to[4][2] = { { 120, 60 }, { 420, 150 }, { 90, 420 }, { 330, 330 } };
        const int wide[4] = { 90, 130, 320, 310 }, all[4] = { 0, 0, 1536, 1024 };
        Affine a, b, big_ = { { 4, 0, 0, 0, 4, 0 } }, less = { { .25, 0, 0, 0, .25, 0 } };
        CHECK(affine_corners(wide, to, &a));
        Origin huge = *o0;
        big_ = affine_after(&big_, o0->m);
        memcpy(huge.m, big_.m, sizeof huge.m);
        Store *from = letters_part(project_current(), &huge, (const int[4]){ 0, 0, 2048, 2048 }), *like = store_new(0, 0, 6, 4);
        b = affine_after(&a, less.m);
        store_affine_again(from, like, &b, true, all);
        Edit e = { .kind = EDIT_LAYER_SCALE, .b = 1, .c = 1 };
        memcpy(e.m, a.m, sizeof e.m);
        edit_do(e);
        l = top();
        double sum = 0;
        int most = 0;
        for (int y = 0; y < 900; y++) for (int x = 0; x < 1300; x++) {
            int d = abs((int)(pixel(like, x, y) >> 24) - (int)(pixel(l->store, x, y) >> 24));
            sum += d;
            most = imax(most, d);
        }
        CHECK(l->origin && affine_bends(l->origin->m) && ink(l->store) > one / 2 && sum < (double)ink(l->store) * .03 && most < 90);
        printf("text in perspective: %.2f %% apart, %d at most\n", sum * 100 / (double)ink(l->store), most);
        store_free(from);
        store_free(like);
    }
    /* saved with its font, and drawn from it in another place */
    const char *why;
    int missing = -1;
    edit_do((Edit){ .kind = EDIT_PROJECT, .a = CM_RGB, .c = UNIT_PX, .d = MEDIA_PACK + 1 });
    now();
    frozen = 0;
    paint_freeze(keep, NULL);
    while (!frozen) Sleep(1);
    CHECK(project_save(copy, file("t.irop"), &missing) && missing == 0);
    project_free(copy);
    Project *p = project_load(file("t.irop"), &why);
    CHECK(p != NULL);
    if (p) {
        const Canvas *c = p->canvas.v[0];
        const Origin *q = canvas_layer(c)->origin;
        CHECK(q && q->size == 80 && q->color == 0xFF3060C0 && !strcmp(q->text, words) && !strcmp(q->family, "Arial"));
        CHECK(p->res.n == 2 && strchr(p->res.v[1].path, '|'));
        Origin lost = *q;
        lost.family[0] = 0;                     /* so that the one of Windows cannot help */
        s = media_draw(p, &lost, c->tw, c->th);
        CHECK(s && same(s, canvas_layer(c)->store));
        store_free(s);
        str_copy(lost.res, sizeof lost.res, "nothing.ttf");
        CHECK(!media_draw(p, &lost, c->tw, c->th));
        str_copy(lost.family, sizeof lost.family, "arial");
        s = media_draw(p, &lost, c->tw, c->th);     /* and now it can */
        CHECK(s && same(s, canvas_layer(c)->store));
        store_free(s);
    }
    project_free(p);
    paint_undo();
    paint_undo();                               /* how it keeps its files */
    paint_undo();
    CHECK(now()->layer.n == was && project_current()->res.n == 1);
}

/* On a station of its own, so that the clipboard of whoever is at the device is left alone. */
static void clipboard(void)
{
    HWINSTA st = CreateWindowStationW(NULL, 0, GENERIC_ALL, NULL);
    if (!st || !SetProcessWindowStation(st)) { puts("media    no station of its own: the clipboard was not tried"); return; }
    HDESK d = CreateDesktopW(L"iro", NULL, NULL, 0, GENERIC_ALL, NULL);
    CHECK(d && SetThreadDesktop(d));
    HWND w = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    u8 *data;
    size_t n;
    CHECK(OpenClipboard(w) && EmptyClipboard() && CloseClipboard());        /* the station may be left from another run */
    CHECK(clipboard_picture(&data, &n) == CLIP_NONE && !clipboard_has_picture());
    BITMAPINFOHEADER h = { .biSize = sizeof h, .biWidth = 40, .biHeight = 30, .biPlanes = 1, .biBitCount = 32 };
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof h + 40 * 30 * 4);
    u8 *p = GlobalLock(g);
    memcpy(p, &h, sizeof h);
    for (int i = 0; i < 40 * 30; i++) ((u32 *)(p + sizeof h))[i] = (u32)(i / 40 * 8) << 8 | 0x20;
    GlobalUnlock(g);
    CHECK(OpenClipboard(w) && EmptyClipboard() && SetClipboardData(CF_DIB, g));
    CloseClipboard();
    CHECK(clipboard_has_picture());
    Picture q = { 0 };
    CHECK(clipboard_picture(&data, &n) == CLIP_DIB && picture_read_dib(data, n, &q) && q.w == 40 && q.h == 30 && q.px[0] == (0xFF000020u | 29 * 8 << 8) && q.px[29 * 40] == 0xFF000020u);
    picture_free(&q);
    mem_free(data);
    size_t size;
    char *png = fs_read(file("foto.png"), &size);
    g = GlobalAlloc(GMEM_MOVEABLE, size);
    memcpy(GlobalLock(g), png, size);
    GlobalUnlock(g);
    CHECK(OpenClipboard(w) && EmptyClipboard() && SetClipboardData(RegisterClipboardFormatW(L"PNG"), g));
    CloseClipboard();
    const char *why;
    CHECK(clipboard_picture(&data, &n) == CLIP_PNG && picture_read(data, n, &q, &why) && q.w == PW && q.px[0] == expected(0, 0));
    picture_free(&q);
    mem_free(data);
    mem_free(png);
    DestroyWindow(w);
}

int main(void)
{
    GetTempPathA(MAX_PATH, dir);
    snprintf(dir + strlen(dir), 40, "iro-media-%lu", GetCurrentProcessId());
    fs_mkdirs(dir);
    jobs_start(nothing);
    make_picture();
    paint_start(&(PaintEvents){ changed, refused });
    Project *p = project_new("m", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("c", 1000, 600, 0, "Capa"), 0);
    paint_open(p);
    pictures();
    text();
    disk();
    fs_remove(file("t.irop"));                  /* not before: once saved, what is open takes its files from there */
    paint_open(NULL);
    now();
    paint_stop();
    placed_forget();
    clipboard();
    jobs_stop();
    fonts_stop();
    fs_remove(file("foto.png"));
    CHECK(fs_remove_empty_dir(dir));
    return REPORT("media");
}
