/* Pictures written by Windows and by Iro, read with our decoders and compared with
   what Windows reads. With folders as arguments, also every picture in them. */
#include "core/str.h"
#include "core/deflate.h"
#include "files/export.h"
#include "files/picture.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "platform/fs.h"
#include "test.h"
#define INITGUID
#include <wincodec.h>

DEFINE_GUID(CLSID_Factory, 0xcacaf262, 0x9370, 0x4615, 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a);
static IWICImagingFactory *factory;
static char path[MAX_PATH + 40];
#define W_ 203
#define H_ 149

static void nothing(void) { }

/* Premultiplied BGRA by Windows, without managing colours. */
static u32 *theirs(const char *file, int *w, int *h)
{
    wchar_t *wp = utf8_to_wide(file);
    IWICBitmapDecoder *d = NULL;
    IWICBitmapFrameDecode *f = NULL;
    IWICFormatConverter *c = NULL;
    u32 *px = NULL;
    UINT x = 0, y = 0;
    if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(factory, wp, NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &d)) && SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &f))) {
        IWICBitmapFrameDecode_GetSize(f, &x, &y);
        IWICImagingFactory_CreateFormatConverter(factory, &c);
        if (SUCCEEDED(IWICFormatConverter_Initialize(c, (IWICBitmapSource *)f, &GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) {
            px = mem_alloc((size_t)x * y * 4);
            if (FAILED(IWICFormatConverter_CopyPixels(c, NULL, x * 4, x * y * 4, (BYTE *)px))) { mem_free(px); px = NULL; }
        }
    }
    if (c) IWICFormatConverter_Release(c);
    if (f) IWICBitmapFrameDecode_Release(f);
    if (d) IWICBitmapDecoder_Release(d);
    mem_free(wp);
    *w = (int)x;
    *h = (int)y;
    return px;
}

typedef struct { double mean; int most; bool same_size; } Apart;

static Apart compare(const u32 *a, const u32 *b, size_t n)
{
    Apart o = { 0, 0, true };
    u64 sum = 0;
    for (size_t i = 0; i < n; i++) for (int k = 0; k < 32; k += 8) { int d = abs((int)(a[i] >> k & 255) - (int)(b[i] >> k & 255)); sum += (u64)d; o.most = imax(o.most, d); }
    o.mean = (double)sum / (double)n / 4;
    return o;
}

static Apart against(const char *file, double *ms)
{
    Apart o = { 0 };
    Picture p;
    const char *why;
    int w, h;
    double t = clock_now();
    bool ok = picture_read_file(file, &p, &why);
    *ms = (clock_now() - t) * 1000;
    u32 *q = theirs(file, &w, &h);
    if (ok && q && p.w == w && p.h == h) o = compare(p.px, q, (size_t)w * (size_t)h);
    else if (!ok) o.most = -1;
    else if (!q) o.most = -2;
    else o.most = p.w == h && p.h == w ? -4 : -3;
    mem_free(q);
    if (ok) picture_free(&p);
    return o;
}

/* ---- written by Windows ---- */

static u32 *sample(int w, int h, bool alpha)
{
    u32 *px = mem_alloc((size_t)w * (size_t)h * 4);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        double a = sin(x * .07) * 60 + 128, b = cos(y * .09 + x * .02) * 90 + 128;
        u32 r = (u32)a, g = (u32)b, c = (u32)((x + y) * 255 / (w + h));
        if ((x / 24 + y / 24) % 5 == 0) { r = 255; g = 240; c = 10; }
        px[y * w + x] = (alpha ? (u32)(x * 255 / w) << 24 : 0xFF000000u) | r << 16 | g << 8 | c;
    }
    return px;
}

static bool windows_write(const GUID *box, const GUID *format, const wchar_t *name, VARIANT *v, bool alpha)
{
    wchar_t *wp = utf8_to_wide(path);
    IWICStream *s = NULL;
    IWICBitmapEncoder *e = NULL;
    IWICBitmapFrameEncode *f = NULL;
    IWICBitmap *b = NULL;
    IWICFormatConverter *c = NULL;
    IWICPalette *pal = NULL;
    IPropertyBag2 *bag = NULL;
    u32 *px = sample(W_, H_, alpha);
    WICPixelFormatGUID got = *format;
    bool ok = SUCCEEDED(IWICImagingFactory_CreateStream(factory, &s)) && SUCCEEDED(IWICStream_InitializeFromFilename(s, wp, GENERIC_WRITE))
        && SUCCEEDED(IWICImagingFactory_CreateEncoder(factory, box, NULL, &e)) && SUCCEEDED(IWICBitmapEncoder_Initialize(e, (IStream *)s, WICBitmapEncoderNoCache))
        && SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(e, &f, &bag))
        && SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(factory, W_, H_, &GUID_WICPixelFormat32bppBGRA, W_ * 4, W_ * H_ * 4, (BYTE *)px, &b));
    if (ok && name) { PROPBAG2 o = { .pstrName = (wchar_t *)name }; ok = SUCCEEDED(IPropertyBag2_Write(bag, 1, &o, v)); }
    if (ok) {
        bool indexed = !memcmp(format, &GUID_WICPixelFormat8bppIndexed, 16) || !memcmp(format, &GUID_WICPixelFormat4bppIndexed, 16) || !memcmp(format, &GUID_WICPixelFormat1bppIndexed, 16) || !memcmp(format, &GUID_WICPixelFormat2bppIndexed, 16);
        int colors = !memcmp(format, &GUID_WICPixelFormat8bppIndexed, 16) ? 256 : !memcmp(format, &GUID_WICPixelFormat4bppIndexed, 16) ? 16 : !memcmp(format, &GUID_WICPixelFormat2bppIndexed, 16) ? 4 : 2;
        IWICImagingFactory_CreatePalette(factory, &pal);
        if (indexed) IWICPalette_InitializeFromBitmap(pal, (IWICBitmapSource *)b, (UINT)colors, alpha && colors == 256);
        IWICImagingFactory_CreateFormatConverter(factory, &c);
        ok = SUCCEEDED(IWICBitmapFrameEncode_Initialize(f, bag)) && SUCCEEDED(IWICBitmapFrameEncode_SetSize(f, W_, H_)) && SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(f, &got))
            && !memcmp(&got, format, 16) && (!indexed || SUCCEEDED(IWICBitmapFrameEncode_SetPalette(f, pal)))
            && SUCCEEDED(IWICFormatConverter_Initialize(c, (IWICBitmapSource *)b, format, WICBitmapDitherTypeNone, indexed ? pal : NULL, 0, WICBitmapPaletteTypeCustom))
            && SUCCEEDED(IWICBitmapFrameEncode_WriteSource(f, (IWICBitmapSource *)c, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_Commit(f)) && SUCCEEDED(IWICBitmapEncoder_Commit(e));
    }
    if (pal) IWICPalette_Release(pal);
    if (c) IWICFormatConverter_Release(c);
    if (b) IWICBitmap_Release(b);
    if (bag) IPropertyBag2_Release(bag);
    if (f) IWICBitmapFrameEncode_Release(f);
    if (e) IWICBitmapEncoder_Release(e);
    if (s) IWICStream_Release(s);
    mem_free(px);
    mem_free(wp);
    return ok;
}

static void windows(void)
{
    static const struct { const GUID *g; const char *name; } formats[] = {
        { &GUID_WICPixelFormat24bppBGR, "24" }, { &GUID_WICPixelFormat32bppBGRA, "32a" }, { &GUID_WICPixelFormat32bppBGR, "32" }, { &GUID_WICPixelFormat8bppGray, "grey8" }, { &GUID_WICPixelFormat16bppGray, "grey16" },
        { &GUID_WICPixelFormat4bppGray, "grey4" }, { &GUID_WICPixelFormat2bppGray, "grey2" }, { &GUID_WICPixelFormatBlackWhite, "bw" }, { &GUID_WICPixelFormat8bppIndexed, "pal8" }, { &GUID_WICPixelFormat4bppIndexed, "pal4" },
        { &GUID_WICPixelFormat2bppIndexed, "pal2" }, { &GUID_WICPixelFormat1bppIndexed, "pal1" }, { &GUID_WICPixelFormat48bppRGB, "48" }, { &GUID_WICPixelFormat64bppRGBA, "64a" }, { &GUID_WICPixelFormat16bppBGR555, "555" },
        { &GUID_WICPixelFormat16bppBGR565, "565" }, { &GUID_WICPixelFormat32bppCMYK, "cmyk" }, { &GUID_WICPixelFormat32bppPBGRA, "32p" },
    };
    VARIANT lace = { .vt = VT_BOOL, .boolVal = VARIANT_TRUE }, v = { .vt = VT_UI1 };
    struct { const char *name; const GUID *box; const wchar_t *option; VARIANT v; } ways[24];
    int n = 0;
#define WAY(s, b, o, val) (ways[n].name = s, ways[n].box = &b, ways[n].option = o, ways[n++].v = val)
    WAY("png", GUID_ContainerFormatPng, NULL, v);
    WAY("png interlaced", GUID_ContainerFormatPng, L"InterlaceOption", lace);
    for (int i = 2; i <= 6; i++) { v.bVal = (BYTE)i; WAY("png filter", GUID_ContainerFormatPng, L"FilterOption", v); }
    static const BYTE packs[] = { WICTiffCompressionNone, WICTiffCompressionLZW, WICTiffCompressionRLE, WICTiffCompressionZIP, WICTiffCompressionLZWHDifferencing };
    for (int i = 0; i < COUNT(packs); i++) { v.bVal = packs[i]; WAY("tiff", GUID_ContainerFormatTiff, L"TiffCompressionMethod", v); }
    for (int i = 1; i <= 3; i++) { v.bVal = (BYTE)i; WAY("jpeg", GUID_ContainerFormatJpeg, L"JpegYCrCbSubsampling", v); }
    WAY("gif", GUID_ContainerFormatGif, NULL, v);
    WAY("bmp", GUID_ContainerFormatBmp, NULL, v);
    int read = 0;
    for (int i = 0; i < n; i++)
        for (int k = 0; k < COUNT(formats); k++) {
            double ms;
            bool jpeg = !strcmp(ways[i].name, "jpeg"), cmyk = !strcmp(formats[k].name, "cmyk");
            if (!windows_write(ways[i].box, formats[k].g, ways[i].option, &ways[i].v, k == 1 || k == 8 || k == 13 || k == 17)) continue;
            read++;
            Apart a = against(path, &ms);
            /* four inks are another matter: each one has its own idea of them */
            bool good = cmyk ? a.most >= 0 : jpeg ? a.most >= 0 && a.most <= 4 && a.mean < .5 : a.most >= 0 && a.most <= 1;
            checks++;
            if (!good) { bad++; printf("%s %d of %s: mean %.2f, most %d\n", ways[i].name, ways[i].v.bVal, formats[k].name, a.mean, a.most); }
        }
    printf("picture  %d kinds written by Windows\n", read);
    CHECK(read > 60);
}

/* ---- damage ---- */

/* Many times the same file, each with some bytes changed or cut short. */
static void damage(const u8 *data, size_t n, int times, int *tried, int *opened)
{
    static u32 seed = 11;
    u8 *copy = mem_alloc(n);
    for (int i = 0; i < times; i++) {
        memcpy(copy, data, n);
        size_t len = n;
        for (int k = 0; k < 1 + i % 4; k++) {
            seed = seed * 1664525 + 1013904223;
            copy[(i & 1 ? seed >> 4 : seed >> 8 & 511) % n] = (u8)(seed >> 24);
        }
        if (i % 5 == 0) len = 16 + (seed >> 3) % (n - 16);
        Picture p;
        const char *why;
        ++*tried;
        if (picture_read(copy, len, &p, &why)) { ++*opened; CHECK(p.w > 0 && p.h > 0 && p.px); picture_free(&p); }
    }
    mem_free(copy);
}

/* Files as others write them. What comes out is known by its sum or, where the last digit
   of a sum may change it, by the same picture kept without loss. */
static void samples(void)
{
    static const struct { const char *name; u32 crc; } exact[] = {
        { "loss.webp", 0xF4B606D5u }, { "alpha.webp", 0x6AF9567Du }, { "exact.webp", 0xC00BACA1u }, { "few.webp", 0x0206657Fu }, { "exact.jxl", 0xC00BACA1u }, { "few.jxl", 0x0206657Fu },
    };
    static const char *const close[] = { "photo.jxl", "alpha.jxl", "letters.jxl" };
    int tried = 0, opened = 0;
    char s[MAX_PATH];
    const char *why;
    double t = clock_now();
    for (int i = 0; i < COUNT(exact) + COUNT(close); i++) {
        const char *name = i < COUNT(exact) ? exact[i].name : close[i - COUNT(exact)];
        snprintf(s, sizeof s, "tests\\samples\\%s", name);
        size_t n;
        u8 *data = (u8 *)fs_read(s, &n);
        Picture p, q;
        bool ok = data && picture_read(data, n, &p, &why);
        CHECK(ok);
        if (!ok) { printf("%s cannot be read\n", s); mem_free(data); continue; }
        if (i < COUNT(exact)) CHECK(crc32_add(0, p.px, (size_t)p.w * (size_t)p.h * 4) == exact[i].crc);
        else {
            strcat(s, ".webp");
            bool other = picture_read_file(s, &q, &why);
            CHECK(other && p.w == q.w && p.h == q.h);
            int most = 0;
            for (int k = 0; other && k < p.w * p.h; k++) for (int b = 0; b < 32; b += 8) most = imax(most, abs((int)(p.px[k] >> b & 255) - (int)(q.px[k] >> b & 255)));
            CHECK(most <= 2);
            if (other) picture_free(&q);
        }
        picture_free(&p);
        damage(data, n, 300, &tried, &opened);
        mem_free(data);
    }
    printf("picture  %d of %d damaged samples could still be read, %.1f s\n", opened, tried, clock_now() - t);
}

static void damaged(void)
{
    static const GUID *const box[] = { &GUID_ContainerFormatPng, &GUID_ContainerFormatTiff, &GUID_ContainerFormatJpeg, &GUID_ContainerFormatGif, &GUID_ContainerFormatBmp };
    int opened = 0, tried = 0;
    for (int b = 0; b < COUNT(box); b++) {
        if (!windows_write(box[b], b == 3 ? &GUID_WICPixelFormat8bppIndexed : &GUID_WICPixelFormat24bppBGR, NULL, NULL, false)) { CHECK(false); continue; }
        size_t n;
        u8 *data = (u8 *)fs_read(path, &n);
        damage(data, n, 400, &tried, &opened);
        mem_free(data);
    }
    printf("picture  %d of %d damaged ones could still be read, none did worse\n", opened, tried);
}

/* ---- those that are there ---- */

static void folder(const char *dir)
{
    FsList l = { 0 };
    fs_list(dir, &l);
    for (int i = 0; i < l.n; i++) {
        char s[1024];
        double ms;
        snprintf(s, sizeof s, "%s\\%s", dir, l.v[i].name);
        if (l.v[i].dir) { folder(s); continue; }
        if (!picture_is_file(s)) continue;
        Apart a = against(s, &ms);
        printf("%-60.60s %7.1f ms  mean %.3f  most %d\n", l.v[i].name, ms, a.mean, a.most);
    }
    vec_free(&l);
}

static int pair_most = 0;
static double pair_mean = 0;
static u32 argb8(u32 a, u32 r, u32 g, u32 b) { return a << 24 | (r * a + 127) / 255 << 16 | (g * a + 127) / 255 << 8 | (b * a + 127) / 255; }

/* "x.webp" and "x.raw", with its pixels as somebody else reads them: width, height, RGBA. */
static void pairs(const char *dir)
{
    FsList l = { 0 };
    fs_list(dir, &l);
    double all = 0, big = 0;
    int n = 0;
    for (int i = 0; i < l.n; i++) {
        char s[1024];
        size_t len;
        if (l.v[i].dir || strstr(l.v[i].name, ".raw")) continue;
        snprintf(s, sizeof s, "%s\\%s.raw", dir, l.v[i].name);
        u8 *d = (u8 *)fs_read(s, &len);
        if (!d) continue;
        snprintf(s, sizeof s, "%s\\%s", dir, l.v[i].name);
        Picture p;
        const char *why;
        double t = clock_now();
        bool ok = picture_read_file(s, &p, &why);
        t = clock_now() - t;
        int w, h, most = 0;
        double sum = 0;
        memcpy(&w, d, 4);
        memcpy(&h, d + 4, 4);
        ok = ok && p.w == w && p.h == h && len == 8 + (size_t)w * (size_t)h * 4;
        for (size_t k = 0; ok && k < (size_t)w * (size_t)h; k++) {
            const u8 *q = d + 8 + k * 4;
            u32 a = q[3], c = p.px[k], want = argb8(a, q[0], q[1], q[2]);
            for (int b = 0; b < 32; b += 8) { int e = abs((int)(c >> b & 255) - (int)(want >> b & 255)); most = imax(most, e); sum += e; }
        }
        if (ok) { all += t; big += (double)w * h / 1e6; }
        checks++;
        n++;
        double mean = ok ? sum / ((double)w * h * 4) : -1;
        if (!ok || most > pair_most || mean > pair_mean) { bad++; printf("%-50.50s %s mean %.4f most %d\n", l.v[i].name, ok ? "" : why, mean, most); }
        picture_free(&p);
        mem_free(d);
    }
    printf("picture  %d pairs, %.1f Mpx at %.0f Mpx/s\n", n, big, big / all);
    vec_free(&l);
}

int main(int argc, char **argv)
{
    GetTempPathA(MAX_PATH, path);
    snprintf(path + strlen(path), 40, "iro-picture-%lu", GetCurrentProcessId());
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CHECK(SUCCEEDED(CoCreateInstance(&CLSID_Factory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&factory)));
    jobs_start(nothing);
    if (argc > 2 && !strcmp(argv[1], "pairs")) {
        if (argc > 4) { pair_most = atoi(argv[3]); pair_mean = atof(argv[4]); }
        pairs(argv[2]);
    } else if (argc > 1) for (int i = 1; i < argc; i++) folder(argv[i]);
    else { windows(); damaged(); samples(); }
    fs_remove(path);
    jobs_stop();
    IWICImagingFactory_Release(factory);
    CoUninitialize();
    return REPORT("picture");
}
