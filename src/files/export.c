#include "files/export.h"
#include "color/icc.h"
#include "doc/compose.h"
#include "files/encoder.h"
#include "jobs/jobs.h"
#include "platform/fs.h"

const char *const format_ids[FORMAT_COUNT] = { "png", "jpg", "tif", "bmp", "svg" };
const char *const out_ids[OUT_COUNT] = { "srgb", "p3", "adobe", "cmyk.coated", "cmyk.web", "gray", "bitmap" };
static const Encoder *const encoders[FORMAT_COUNT] = { &encoder_png, &encoder_jpeg, &encoder_tiff, &encoder_bmp, NULL };

static bool inks(OutColor c) { return c == OUT_CMYK_COATED || c == OUT_CMYK_WEB; }

bool export_can(Format f, OutColor c)
{
    if (f == FORMAT_SVG) return c == OUT_SRGB;
    if (inks(c)) return f == FORMAT_JPEG || f == FORMAT_TIFF;
    if (c == OUT_P3 || c == OUT_ADOBE) return f != FORMAT_BMP;
    return c != OUT_BITMAP || f != FORMAT_JPEG;
}

bool export_can_alpha(Format f, OutColor c)
{
    if (f == FORMAT_JPEG || inks(c) || c == OUT_BITMAP) return false;
    return f != FORMAT_BMP || c == OUT_SRGB;
}

OutColor export_best(Format f, ColorMode mode, Print print)
{
    OutColor c = mode == CM_GRAY ? OUT_GRAY : mode == CM_BITMAP ? OUT_BITMAP : mode == CM_CMYK ? (print == PRINT_WEB ? OUT_CMYK_WEB : OUT_CMYK_COATED) : OUT_SRGB;
    return export_can(f, c) ? c : f == FORMAT_SVG ? OUT_SRGB : c == OUT_BITMAP ? OUT_GRAY : OUT_SRGB;
}

/* ---- the pixels ---- */

typedef struct {
    const Project *p;
    const Canvas *c;
    const ExportOptions *o;
    const Encoder *e;
    Image im;
    int at[2];                  /* where it begins in the canvas */
    int first;                  /* the band of the first result of this round */
    BandOut *out;
    volatile LONG bad;
} Work;

static u32 over_white(u32 c)
{
    u32 k = 255 - (c >> 24);
    return 0xFF000000u | ((c & 0xFFFFFF) + k * 0x10101u);
}

u32 export_divide(u32 c)
{
    u32 a = c >> 24, v = c & 0xFF000000u;
    if (a == 255 || !a) return a ? c : 0;
    for (int sh = 0; sh < 24; sh += 8) v |= (u32)imin(255, (int)(((c >> sh & 255) * 255 + a / 2) / a)) << sh;
    return v;
}

static void samples(const Work *w, u32 *px, int n, u8 *out)
{
    const Image *im = &w->im;
    Print print = w->o->color == OUT_CMYK_WEB ? PRINT_WEB : PRINT_COATED;
    for (int i = 0; i < n; i++) px[i] = im->alpha ? export_divide(px[i]) : over_white(px[i]);
    if (w->o->color == OUT_P3 || w->o->color == OUT_ADOBE) rgb_convert(px, n, w->o->color == OUT_P3 ? RGB_P3 : RGB_ADOBE);
    if (im->bits) {
        memset(out, 0, (size_t)im->stride);
        for (int i = 0; i < n; i++) if (color_grey(px[i]) >= 128) out[i >> 3] |= (u8)(128 >> (i & 7));
        return;
    }
    for (int i = 0; i < n; i++) {
        u32 c = px[i];
        if (im->cmyk) print_from_rgb(print, c, out);
        else if (im->channels < 3) { out[0] = color_grey(c); if (im->alpha) out[1] = (u8)(c >> 24); }
        else { out[0] = (u8)(c >> 16); out[1] = (u8)(c >> 8); out[2] = (u8)c; if (im->alpha) out[3] = (u8)(c >> 24); }
        out += im->channels;
    }
}

static void do_band(int k, void *ctx)
{
    Work *w = ctx;
    const Canvas *c = w->c;
    int i = w->e->from_below ? w->im.bands - 1 - (w->first + k) : w->first + k, rows = imin(BAND, w->im.h - i * BAND);
    int left = w->at[0], top = w->at[1] + i * BAND, wide = w->im.w, first = left / TILE, cols = (left + wide - 1) / TILE - first + 1;
    /* inks are worked out from the colours themselves, and not from how the screen shows inks */
    ColorMode mode = inks(w->o->color) && w->p->mode == CM_CMYK ? CM_RGB : w->p->mode;
    u32 *tiles = malloc((size_t)cols * TILE * TILE * sizeof *tiles);
    u32 *row = malloc((size_t)wide * sizeof *row);
    u8 *px = malloc((size_t)w->im.stride * (size_t)rows);
    if (tiles && row && px) {
        for (int y = 0; y < rows;) {    /* a band is in one row of tiles, or in two when it is only a part of the canvas */
            int ty = (top + y) / TILE, from = (top + y) % TILE, n = imin(TILE - from, rows - y);
            for (int x = 0; x < cols; x++) compose_box(c, first + x, ty, (int[4]){ 0, from, TILE, from + n }, tiles + (size_t)x * TILE * TILE, true, mode, w->p->print);
            for (int q = 0; q < n; q++) {
                for (int x = 0; x < cols; x++) {
                    int a = imax(left, (first + x) * TILE), b = imin(left + wide, (first + x + 1) * TILE);
                    memcpy(row + a - left, tiles + (size_t)x * TILE * TILE + (from + q) * TILE + a - (first + x) * TILE, (size_t)(b - a) * sizeof *row);
                }
                samples(w, row, wide, px + (size_t)(y + q) * (size_t)w->im.stride);
            }
            y += n;
        }
        w->e->band(&w->im, i, px, rows, &w->out[k]);
    } else InterlockedIncrement(&w->bad);
    free(tiles);
    free(row);
    free(px);
}

static void describe(Work *w)
{
    Image *im = &w->im;
    OutColor c = w->o->color;
    const int *b = w->o->box;
    bool part = b[2] > b[0] && b[3] > b[1];
    w->at[0] = part ? b[0] : 0;
    w->at[1] = part ? b[1] : 0;
    im->w = part ? b[2] - b[0] : w->c->w;
    im->h = part ? b[3] - b[1] : w->c->h;
    im->bands = (im->h + BAND - 1) / BAND;
    im->alpha = w->o->alpha && w->c->paper >> 24 != 255 && export_can_alpha(w->o->format, c);
    im->cmyk = inks(c);
    im->bits = c == OUT_BITMAP;
    im->channels = im->cmyk ? 4 : (c == OUT_GRAY || im->bits ? 1 : 3) + im->alpha;
    im->stride = im->bits ? (im->w + 7) / 8 : im->w * im->channels;
    im->quality = iclamp(w->o->quality, 1, 100);
    im->dpi = w->p->dpi;
    im->dpi_x = w->p->dpi / w->p->aspect;
    if (im->bits || !w->o->profile) return;
    if (im->cmyk) icc_print(&im->icc, c == OUT_CMYK_WEB ? PRINT_WEB : PRINT_COATED);
    else if (c == OUT_GRAY) icc_grey(&im->icc);
    else icc_rgb(&im->icc, c == OUT_P3 ? RGB_P3 : c == OUT_ADOBE ? RGB_ADOBE : RGB_SRGB);
    im->icc_name = im->cmyk ? "CMYK" : c == OUT_GRAY ? "Gray" : icc_rgb_name(c == OUT_P3 ? RGB_P3 : c == OUT_ADOBE ? RGB_ADOBE : RGB_SRGB);
}

const char *export_canvas(const Project *p, int canvas, const ExportOptions *o, const char *path)
{
    Work w = { .p = p, .c = p->canvas.v[canvas], .o = o, .e = encoders[o->format] };
    if (!export_can(o->format, o->color)) return "export.error.color";
    if (o->format == FORMAT_SVG) return export_svg(p, w.c, o, path);
    FsOut *f = fs_out_open(path);
    if (!f) return "export.error.write";
    if (p->mode == CM_CMYK) print_prepare(p->print);
    if (inks(o->color)) print_prepare(o->color == OUT_CMYK_WEB ? PRINT_WEB : PRINT_COATED);
    describe(&w);
    StrBuf b = { 0 };
    w.e->head(&w.im, &b);
    fs_out_add(f, b.s, b.n);
    int most = jobs_workers() + 1;
    w.out = mem_alloc((size_t)most * sizeof *w.out);
    for (; w.first < w.im.bands && !w.bad; w.first += most) {
        int n = imin(most, w.im.bands - w.first);
        jobs_for(n, do_band, &w);
        for (int k = 0; k < n; k++) {
            if (w.e->placed) w.e->placed(&w.im, w.e->from_below ? w.im.bands - 1 - (w.first + k) : w.first + k, fs_out_at(f), &w.out[k]);
            fs_out_add(f, w.out[k].out.s, w.out[k].out.n);
            sb_free(&w.out[k].out);
        }
    }
    b.n = 0;
    w.e->tail(&w.im, fs_out_at(f), &b);
    fs_out_add(f, b.s, b.n);
    if (w.im.at4) fs_out_patch(f, 4, &w.im.at4, 4);
    bool big = o->format == FORMAT_TIFF && fs_out_at(f) >= 0xFFFFFFFFu;     /* it counts in 32 bits */
    sb_free(&b);
    sb_free(&w.im.icc);
    mem_free(w.im.own);
    mem_free(w.out);
    if (!fs_out_close(f, !w.bad && !big)) return w.bad ? "export.error.memory" : big ? "export.error.big" : "export.error.write";
    return NULL;
}
