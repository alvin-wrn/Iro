/* Writes every kind of file and reads it again: pictures with the decoders of
   Windows, projects with ours. */
#include "doc/compose.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "files/export.h"
#include "files/project_file.h"
#include "files/resources.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "platform/fs.h"
#include "test.h"
#define INITGUID
#include <wincodec.h>

DEFINE_GUID(CLSID_Factory, 0xcacaf262, 0x9370, 0x4615, 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a);

#define W_ 1300
#define H_ 700

static char dir[MAX_PATH + 40];
static IWICImagingFactory *factory;

static int missing;

static void nothing(void) { }
static void changed(bool structure) { (void)structure; }
static void refused(const char *why) { (void)why; }
static const char *file(const char *name) { static char s[2][400]; static int i; char *o = s[i ^= 1]; snprintf(o, 400, "%s\\%s", dir, name); return o; }

/* As BGRA, converted by Windows with the profile the file has when `managed`. */
static u32 *decode(const char *path, int *w, int *h, double *dpi, u32 *profile, WICPixelFormatGUID *kind)
{
    wchar_t *wp = utf8_to_wide(path);
    IWICBitmapDecoder *d = NULL;
    IWICBitmapFrameDecode *f = NULL;
    IWICFormatConverter *c = NULL;
    IWICColorContext *icc = NULL;
    u32 *px = NULL;
    UINT x = 0, y = 0, n = 0;
    double dy;
    if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(factory, wp, NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &d)) && SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &f))) {
        IWICBitmapFrameDecode_GetSize(f, &x, &y);
        IWICBitmapFrameDecode_GetResolution(f, dpi, &dy);
        IWICBitmapFrameDecode_GetPixelFormat(f, kind);
        IWICImagingFactory_CreateColorContext(factory, &icc);
        IWICBitmapFrameDecode_GetColorContexts(f, 1, &icc, &n);
        *profile = 0;
        if (n) IWICColorContext_GetProfileBytes(icc, 0, NULL, profile);
        IWICImagingFactory_CreateFormatConverter(factory, &c);
        if (SUCCEEDED(IWICFormatConverter_Initialize(c, (IWICBitmapSource *)f, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) {
            px = mem_alloc((size_t)x * y * 4);
            if (FAILED(IWICFormatConverter_CopyPixels(c, NULL, x * 4, x * y * 4, (BYTE *)px))) { mem_free(px); px = NULL; }
        }
    }
    if (c) IWICFormatConverter_Release(c);
    if (icc) IWICColorContext_Release(icc);
    if (f) IWICBitmapFrameDecode_Release(f);
    if (d) IWICBitmapDecoder_Release(d);
    mem_free(wp);
    *w = (int)x;
    *h = (int)y;
    return px;
}

static int most_apart(u32 a, u32 b)
{
    int d = 0;
    for (int sh = 0; sh < 32; sh += 8) d = imax(d, abs((int)(a >> sh & 255) - (int)(b >> sh & 255)));
    return d;
}

static u32 expected(const Project *p, int x, int y, OutColor c, bool alpha)
{
    u32 v = 0;
    compose_pick(p->canvas.v[p->active], x, y, &v);
    u32 a = v >> 24;
    if (!alpha && a < 255) {
        u32 o = 0xFF000000u;
        for (int sh = 0; sh < 24; sh += 8) o |= ((v >> sh & 255) * a + 255 * (255 - a) + 127) / 255 << sh;
        v = o;
    }
    if (c == OUT_GRAY) v = (v & 0xFF000000u) | color_grey(v) * 0x10101u;
    if (c == OUT_BITMAP) v = color_grey(v) >= 128 ? 0xFFFFFFFF : 0xFF000000;
    return v;
}

static void pictures(const Project *p)
{
    for (int f = 0; f < FORMAT_SVG; f++)          /* that one is in vector_test */
        for (int c = 0; c < OUT_COUNT; c++) {
            if (!export_can((Format)f, (OutColor)c)) continue;
            char name[64];
            snprintf(name, sizeof name, "a-%s.%s", out_ids[c], format_ids[f]);
            ExportOptions o = { (Format)f, (OutColor)c, 95, true, true };
            const char *why = export_canvas(p, 0, &o, file(name));
            CHECK(!why);
            int w, h;
            u32 icc;
            double dpi = 0;
            WICPixelFormatGUID kind;
            u32 *px = decode(file(name), &w, &h, &dpi, &icc, &kind);
            bool inks = c == OUT_CMYK_COATED || c == OUT_CMYK_WEB;
            if (!px) { printf("%s cannot be read\n", name); CHECK(px != NULL); continue; }
            if (w != W_ || h != H_ || fabs(dpi - 300) >= .6) printf("%s: %d x %d, %.2f dpi\n", name, w, h, dpi);
            CHECK(w == W_ && h == H_ && fabs(dpi - 300) < .6);
            if (f != FORMAT_BMP && c != OUT_BITMAP && !icc) { printf("%s has no profile\n", name); CHECK(icc); }
            if (inks) CHECK(IsEqualGUID(&kind, &GUID_WICPixelFormat32bppCMYK));
            if (c == OUT_SRGB || c == OUT_GRAY || c == OUT_BITMAP) {
                bool alpha = export_can_alpha((Format)f, (OutColor)c);
                int worst = 0;
                double sum = 0;
                for (int y = 0; y < H_; y += 3) for (int x = 0; x < W_; x += 3) {
                    u32 e = expected(p, x, y, (OutColor)c, alpha), g = px[y * W_ + x];
                    if (!(e >> 24) && !(g >> 24)) continue;
                    int d = most_apart(e, g);
                    worst = imax(worst, d);
                    sum += d;
                }
                sum /= (H_ / 3) * (W_ / 3);
                if (f == FORMAT_JPEG ? sum > 2.5 : worst > 1) printf("%s: apart %.2f, %d at most\n", name, sum, worst);
                CHECK(f == FORMAT_JPEG ? sum <= 2.5 : worst <= 1);
            }
            mem_free(px);
            fs_remove(file(name));
        }
}

/* Windows reads the inks with the profile we wrote: it has to see what we show. */
static void managed(const Project *p, OutColor c, Print print)
{
    ExportOptions o = { FORMAT_TIFF, c, 95, false, true };
    CHECK(!export_canvas(p, 0, &o, file("m.tif")));
    wchar_t *wp = utf8_to_wide(file("m.tif"));
    IWICBitmapDecoder *d = NULL;
    IWICBitmapFrameDecode *f = NULL;
    IWICColorContext *from = NULL, *to = NULL;
    IWICColorTransform *t = NULL;
    UINT n = 0;
    double sum = 0;
    int count = 0;
    IWICImagingFactory_CreateDecoderFromFilename(factory, wp, NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &d);
    IWICBitmapDecoder_GetFrame(d, 0, &f);
    IWICImagingFactory_CreateColorContext(factory, &from);
    IWICImagingFactory_CreateColorContext(factory, &to);
    IWICColorContext_InitializeFromExifColorSpace(to, 1);
    IWICBitmapFrameDecode_GetColorContexts(f, 1, &from, &n);
    IWICImagingFactory_CreateColorTransformer(factory, &t);
    HRESULT hr = IWICColorTransform_Initialize(t, (IWICBitmapSource *)f, from, to, &GUID_WICPixelFormat32bppBGRA);
    u32 *px = mem_alloc(W_ * H_ * 4);
    if (SUCCEEDED(hr)) hr = IWICColorTransform_CopyPixels(t, NULL, W_ * 4, W_ * H_ * 4, (BYTE *)px);
    CHECK(SUCCEEDED(hr));
    for (int y = 0; y < H_; y += 5) for (int x = 0; x < W_; x += 5) { sum += most_apart(px[y * W_ + x], print_proof(print, expected(p, x, y, OUT_SRGB, false))); count++; }
    printf("files    %s as Windows sees it: %.2f of 255 apart\n", out_ids[c], sum / count);
    CHECK(sum / count < 6);
    mem_free(px);
    IWICColorTransform_Release(t);
    IWICColorContext_Release(from);
    IWICColorContext_Release(to);
    IWICBitmapFrameDecode_Release(f);
    IWICBitmapDecoder_Release(d);
    mem_free(wp);
    fs_remove(file("m.tif"));
}

static bool same_guide(Guide a, Guide b) { a.layer = b.layer; return guide_same(&a, &b); }
static int place(const Canvas *c, int k)
{
    u32 id = c->tree.v[k].id;
    return c->tree.v[k].kind == NEST_LAYER ? canvas_find_layer(c, id) : c->tree.v[k].kind == NEST_GUIDE ? canvas_find_guide(c, id) : 0;
}

static bool same_project(const Project *a, const Project *b)
{
    bool ok = !strcmp(a->name, b->name) && a->mode == b->mode && a->print == b->print && a->dpi == b->dpi && a->unit == b->unit && a->canvas.n == b->canvas.n && a->active == b->active;
    for (int i = 0; i < a->canvas.n && ok; i++) {
        const Canvas *x = a->canvas.v[i], *y = b->canvas.v[i];
        ok = !strcmp(x->name, y->name) && x->w == y->w && x->h == y->h && x->paper == y->paper && x->layer.n == y->layer.n && x->active == y->active && x->guide.n == y->guide.n;
        for (int g = 0; g < x->guide.n && ok; g++) ok = canvas_find_layer(x, x->guide.v[g].layer) == canvas_find_layer(y, y->guide.v[g].layer) && same_guide(x->guide.v[g], y->guide.v[g]);
        ok = ok && x->tree.n == y->tree.n && x->group.n == y->group.n;
        for (int k = 0; k < x->tree.n && ok; k++) ok = x->tree.v[k].kind == y->tree.v[k].kind && x->tree.v[k].depth == y->tree.v[k].depth && place(x, k) == place(y, k);
        for (int k = 0; k < x->tree.n && ok; k++) {
            if (x->tree.v[k].kind != NEST_GROUP) continue;
            const Group *m = &x->group.v[canvas_find_group(x, x->tree.v[k].id)], *n = &y->group.v[canvas_find_group(y, y->tree.v[k].id)];
            ok = !strcmp(m->name, n->name) && m->hidden == n->hidden && m->locked == n->locked && m->folded == n->folded;
        }
        for (int k = 0; k < x->layer.n && ok; k++) {
            const Layer *l = &x->layer.v[k], *m = &y->layer.v[k];
            ok = !strcmp(l->name, m->name) && l->blend == m->blend && l->opacity == m->opacity && l->hidden == m->hidden && l->locked == m->locked && l->keep_alpha == m->keep_alpha;
            for (int t = 0; t < l->store->w * l->store->h && ok; t++) {
                const Block *p = l->store->at[t], *q = store_get(m->store, l->store->x0 + t % l->store->w, l->store->y0 + t / l->store->w);
                ok = p && q ? !memcmp(p->px, q->px, sizeof p->px) : !q || !p;
            }
        }
    }
    return ok;
}

static void projects(const Project *p)
{
    const char *why;
    CHECK(project_save(p, file("a.iro"), &missing));
    Project *q = project_load(file("a.iro"), &why);
    CHECK(q && same_project(p, q));
    project_free(q);
    /* broken files are refused, and never more than that */
    size_t n;
    char *data = fs_read(file("a.iro"), &n);
    CHECK(data != NULL);
    int opened = 0;
    double look[4] = { 0 };                         /* the small picture of it: only that is let be wrong */
    for (size_t i = n / 2; i + 100 < n; i++) if (!memcmp(data + i, "\"preview\"", 9)) { CHECK(sscanf(data + i + 9, ": [ %lf , %lf , %lf , %lf", &look[0], &look[1], &look[2], &look[3]) == 4); break; }
    u32 seed = 7;
    for (int i = 0; i < 60; i++) {
        seed = seed * 1664525 + 1013904223;
        size_t at = i < 30 ? seed % n : n - 1 - seed % 400;
        data[at] ^= 0x15;
        fs_write(file("b.iro"), data, n);
        q = project_load(file("b.iro"), &why);
        opened += q && ((double)at < look[2] || (double)at >= look[2] + look[3]);
        project_free(q);
        data[at] ^= 0x15;
    }
    CHECK(look[3] > 0 && !opened);
    fs_write(file("b.iro"), data, n / 2);
    CHECK(!project_load(file("b.iro"), &why) && !strcmp(why, "file.error.broken"));
    CHECK(!project_load(file("none.iro"), &why) && !strcmp(why, "file.error.read"));
    mem_free(data);
    fs_remove(file("a.iro"));
    fs_remove(file("b.iro"));
}

/* The files a project uses, with each way of keeping them. */
static bool holds(const Project *p, int i, const char *text)
{
    char where[520];
    size_t n = 0;
    resource_where(p, &p->res.v[i], where, sizeof where);
    fs_remove(file("out.bin"));
    char *s = resource_extract(where, file("out.bin")) ? fs_read(file("out.bin"), &n) : NULL;
    bool ok = s && n == strlen(text) && !memcmp(s, text, n);
    mem_free(s);
    fs_remove(file("out.bin"));
    return ok;
}

static void media(Project *p)
{
    static const char *const names[] = { "suelto.iro", "proyecto\\p.iro", "junto.irop" };
    static char big[5000];
    const char *why;
    Peek k;
    memset(big, 'a', sizeof big - 1);
    p->aspect = 1.5;
    for (int m = 0; m < MEDIA_COUNT; m++) {
        fs_mkdirs(file("origen"));
        fs_mkdirs(file("proyecto"));
        fs_write(file("origen\\Fuente \xC3\xB1.TTF"), big, strlen(big));
        fs_write(file("origen\\foto.png"), "png", 3);
        p->res.n = 0;
        p->id = doc_new_id();
        p->media = (Media)m;
        project_add_resource(p, file("origen\\Fuente \xC3\xB1.TTF"), NULL);
        project_add_resource(p, file("origen\\foto.png"), NULL);
        project_add_resource(p, file("origen\\foto.png"), NULL);        /* another name for the second */
        CHECK(p->res.v[0].kind == RES_FONT && p->res.v[1].kind == RES_IMAGE && !strcmp(p->res.v[2].name, "foto 2.png"));
        CHECK(project_save(p, file(names[m]), &missing) && !missing);
        if (m != MEDIA_LINK) {                  /* it no longer needs the first ones */
            fs_remove(file("origen\\Fuente \xC3\xB1.TTF"));
            fs_remove(file("origen\\foto.png"));
        }
        Project *q = project_load(file(names[m]), &why);
        CHECK(q && same_project(p, q) && q->media == (Media)m && q->aspect == 1.5 && q->res.n == 3);
        CHECK(q && holds(q, 0, big) && holds(q, 1, "png") && holds(q, 2, "png"));
        /* the one in memory goes on, and so does the one just opened */
        CHECK(project_save(p, file(names[m]), &missing) && !missing);
        CHECK(q && project_save(q, file(names[m]), &missing) && !missing && holds(q, 0, big));
        project_free(q);
        CHECK(project_peek(file(names[m]), &k) && k.w == W_ && k.canvases == 2 && k.px && k.pw == PREVIEW && k.ph == (int)(H_ * (PREVIEW / (W_ * 1.5)) + .5));
        mem_free(k.px);
        /* from this way to a self-contained copy somewhere else */
        p->media = MEDIA_PACK;
        CHECK(project_save(p, file("otro.irop"), &missing) && !missing);
        q = project_load(file("otro.irop"), &why);
        CHECK(q && holds(q, 0, big) && holds(q, 2, "png"));
        project_free(q);
        FsList list = { 0 };
        fs_list(file("proyecto\\images"), &list);
        CHECK(m < MEDIA_FOLDER || list.n == 2);                         /* saved three times, copied once */
        vec_free(&list);
    }
    size_t n;
    char *data = fs_read(file("junto.irop"), &n);
    u32 seed = 11;
    int opened = 0;
    for (int i = 0; i < 40 && data; i++) {
        seed = seed * 1664525 + 1013904223;
        size_t at = i < 10 ? seed % n : n - 1 - seed % 700;
        data[at] ^= 0x15;
        fs_write(file("roto.irop"), data, n);
        Project *q = project_load(file("roto.irop"), &why);
        opened += q != NULL;
        project_free(q);
        if (project_peek(file("roto.irop"), &k)) mem_free(k.px);
        data[at] ^= 0x15;
    }
    printf("files    %d of 40 damaged archives could still be read\n", opened);
    mem_free(data);
    static const char *const all[] = { "suelto.iro", "proyecto\\p.iro", "junto.irop", "otro.irop", "roto.irop", "proyecto\\fonts\\Fuente \xC3\xB1.TTF",
                                       "proyecto\\images\\foto.png", "proyecto\\images\\foto 2.png", "origen\\foto.png", "origen\\Fuente \xC3\xB1.TTF" };
    static const char *const dirs[] = { "proyecto\\fonts", "proyecto\\images", "proyecto", "origen" };
    for (int i = 0; i < COUNT(all); i++) fs_remove(file(all[i]));
    for (int i = 0; i < COUNT(dirs); i++) CHECK(fs_remove_empty_dir(file(dirs[i])));
}

static volatile LONG frozen;
static Project *copy;
static void keep(Project *p, void *user) { (void)user; copy = p; InterlockedIncrement(&frozen); }

static void speed(void)
{
    /* a big one, all painted */
    Project *p = project_new("Big", CM_RGB, PRINT_COATED, 300, UNIT_PX);
    Canvas *c = canvas_make("Big", 6000, 4000, 0xFFFFFFFF, "Layer 1");
    u32 seed = 3;
    for (int i = 0; i < c->tw * c->th; i++) {
        Block *b = c->layer.v[0].store->at[i] = block_new();
        for (int k = 0; k < TILE * TILE; k++) { seed = seed * 1664525 + 1013904223; b->px[k] = 0xFF000000 | (u32)(k / TILE + (i * 7 & 127)) << 16 | (u32)(k % TILE / 2) << 8 | (100 + (seed >> 30)); }
    }
    project_add(p, c, 0);
    double t = clock_now();
    CHECK(project_save(p, file("big.iro"), &missing));
    double a = clock_now();
    const char *why;
    Project *q = project_load(file("big.iro"), &why);
    double b = clock_now();
    CHECK(q != NULL);
    project_free(q);
    printf("files    a project of 24 Mpx: saved in %.0f ms, opened in %.0f ms;", (a - t) * 1000, (b - a) * 1000);
    for (int f = 0; f < FORMAT_SVG; f++) {
        ExportOptions o = { (Format)f, OUT_SRGB, 90, false, true };
        t = clock_now();
        CHECK(!export_canvas(p, 0, &o, file("big")));
        printf(" %s %.0f ms", format_ids[f], (clock_now() - t) * 1000);
    }
    printf("\n");
    fs_remove(file("big"));
    fs_remove(file("big.iro"));
    project_free(p);
}

int main(void)
{
    char temp[MAX_PATH];
    GetTempPathA(sizeof temp, temp);
    snprintf(dir, sizeof dir, "%siro-files-test-%lu", temp, GetCurrentProcessId());
    fs_mkdirs(dir);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CHECK(SUCCEEDED(CoCreateInstance(&CLSID_Factory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&factory)));
    jobs_start(nothing);
    paint_start(&(PaintEvents){ changed, refused });
    Project *p = project_new("Dibujo \xC3\xB1", CM_RGB, PRINT_WEB, 300, UNIT_MM);
    project_add(p, canvas_make("Uno", W_, H_, 0, "Capa 1"), 0);
    project_add(p, canvas_make("Dos", 90, 4000, 0xFF102030, "Capa 1"), 1);
    paint_open(p);
    const Brush colors[] = { { 0xFFE03020, 300, .2f, .7f, 1, .1f, false }, { 0xFF2060E0, 200, 1, 1, 1, .1f, false }, { 0xFF30A040, 250, .5f, .5f, 1, .1f, false } };
    for (int i = 0; i < 3; i++) {
        paint_begin(&colors[i]);
        paint_to(100, 100.f + (float)i * 200);
        paint_to(1200, 600.f - (float)i * 150);
        paint_end();
        edit_do((Edit){ .kind = EDIT_LAYER_ADD, .text = "Capa" });
        edit_do((Edit){ .kind = EDIT_LAYER_BLEND, .a = i ? BLEND_NORMAL : BLEND_MULTIPLY });
    }
    edit_do((Edit){ .kind = EDIT_LAYER_LOCKED, .a = 1 });
    edit_do((Edit){ .kind = EDIT_LAYER_COPY, .layer = 0, .text = " copia" });
    edit_do((Edit){ .kind = EDIT_GUIDE_ADD, .b = 1, .v = 123.25 });
    edit_do((Edit){ .kind = EDIT_GUIDE_ADD, .b = 0, .v = 40 });
    edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = -1, .guide = { .shape = GUIDE_LINE, .x = 100.5, .y = 20, .angle = 33.3 } });
    edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = -1, .guide = { .shape = GUIDE_ARC, .x = 300, .y = 200, .angle = 10, .radius = 77.7, .sweep = 123.4 } });
    for (int i = 0; i < CURVE_KINDS; i++) {
        double pt[200][2];
        for (int k = 0; k < 200; k++) { pt[k][0] = k * 5.125; pt[k][1] = k * k % 97; }
        edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = -1, .guide = { .shape = GUIDE_CURVE, .curve = curve_new((CurveKind)i, i == 1, pt, 200), .color = 0xFF112233, .name = "Curva" } });
    }
    paint_wait();
    jobs_drain_ui();
    {
        /* a group in another, with layers and guides, and a guide that goes with a layer */
        const Canvas *c = project_canvas();
        u32 *ids = mem_alloc(4 * sizeof *ids), l = c->layer.v[1].id, last = c->guide.v[c->guide.n - 1].id;
        ids[0] = l; ids[1] = c->layer.v[2].id; ids[2] = c->guide.v[0].id;
        edit_do((Edit){ .kind = EDIT_GROUP_ADD, .text = "Dentro", .ids = ids, .nids = 3 });
        paint_wait();
        jobs_drain_ui();
        u32 in = project_canvas()->group.v[0].id;
        edit_do((Edit){ .kind = EDIT_GROUP_ADD, .text = "Fuera", .node = in });
        edit_do((Edit){ .kind = EDIT_NODE_HIDDEN, .node = in, .a = 1 });
        edit_do((Edit){ .kind = EDIT_GROUP_FOLD, .node = in, .a = 1 });
        edit_do((Edit){ .kind = EDIT_NODE_MOVE, .node = last, .up = l });
        paint_wait();
        jobs_drain_ui();
        c = project_canvas();
        CHECK(c->group.n == 2 && c->guide.v[canvas_find_guide(c, last)].layer == l && layer_unseen(&c->layer.v[canvas_find_layer(c, l)]) && c->tree.v[nest_find(c, last)].depth == 3);
    }
    paint_freeze(keep, NULL);
    paint_wait();
    while (!frozen) Sleep(1);
    pictures(copy);
    managed(copy, OUT_CMYK_COATED, PRINT_COATED);
    managed(copy, OUT_CMYK_WEB, PRINT_WEB);
    projects(copy);
    media(copy);
    project_free(copy);
    speed();
    paint_stop();
    jobs_stop();
    IWICImagingFactory_Release(factory);
    CoUninitialize();
    CHECK(fs_remove_empty_dir(dir));
    return REPORT("files");
}
