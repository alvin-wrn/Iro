#include "files/picture.h"
#include "color/icc_read.h"
#include "files/decoder.h"
#include "files/resources.h"
#include "jobs/jobs.h"
#include "platform/fs.h"

#define MOST 32768              /* on a side, as a canvas */

bool raw_room(Raw *r, double w, double h)
{
    free(r->px);
    r->px = NULL;
    if (!(w >= 1 && h >= 1 && w <= MOST && h <= MOST)) return false;
    r->w = (int)w;
    r->h = (int)h;
    return (r->px = calloc((size_t)r->w * (size_t)r->h, 4)) != NULL;
}

/* ---- finishing ---- */

typedef struct { Raw *r; const IccMap *map; u32 *to; } Finish;
#define ROWS 32

static void straight(u32 *px, int n)
{
    for (int i = 0; i < n; i++) {
        u32 c = px[i], a = c >> 24;
        if (a == 255 || !a) continue;
        px[i] = argb(a, (u32)imin(255, (int)(((c >> 16 & 255) * 255 + a / 2) / a)), (u32)imin(255, (int)(((c >> 8 & 255) * 255 + a / 2) / a)), (u32)imin(255, (int)(((c & 255) * 255 + a / 2) / a)));
    }
}

static void rows(int i, void *ctx)
{
    const Finish *f = ctx;
    const Raw *r = f->r;
    u32 *px = r->px + (size_t)i * ROWS * (size_t)r->w;
    int n = imin(ROWS, r->h - i * ROWS) * r->w;
    if (r->premultiplied && f->map) straight(px, n);
    if (f->map) icc_apply(f->map, px, n);
    if (!r->alpha) return;
    for (int k = 0; k < n; k++) {
        u32 c = px[k], a = c >> 24;
        if (a == 255) continue;
        if (r->premultiplied && !f->map) { px[k] = argb(a, (u32)imin((int)a, (int)(c >> 16 & 255)), (u32)imin((int)a, (int)(c >> 8 & 255)), (u32)imin((int)a, (int)(c & 255))); continue; }
        px[k] = a ? argb(a, ((c >> 16 & 255) * a + 127) / 255, ((c >> 8 & 255) * a + 127) / 255, ((c & 255) * a + 127) / 255) : 0;
    }
}

/* The eight ways a camera may have been held. */
static void turn(int i, void *ctx)
{
    const Finish *f = ctx;
    const Raw *r = f->r;
    int t = r->turn, w = t > 4 ? r->h : r->w, h = t > 4 ? r->w : r->h;
    for (int y = i * ROWS; y < imin(h, (i + 1) * ROWS); y++)
        for (int x = 0; x < w; x++) {
            int sx = x, sy = y;
            switch (t) {
            case 2: sx = w - 1 - x; break;
            case 3: sx = w - 1 - x; sy = h - 1 - y; break;
            case 4: sy = h - 1 - y; break;
            case 5: sx = y; sy = x; break;
            case 6: sx = y; sy = w - 1 - x; break;
            case 7: sx = h - 1 - y; sy = w - 1 - x; break;
            case 8: sx = h - 1 - y; sy = x; break;
            }
            f->to[(size_t)y * (size_t)w + (size_t)x] = r->px[(size_t)sy * (size_t)r->w + (size_t)sx];
        }
}

static bool finish(Raw *r, bool ok, Picture *out)
{
    memset(out, 0, sizeof *out);
    if (ok) {
        IccMap *map = r->icc.n ? icc_open(r->icc.s, r->icc.n, r->kind == RAW_CMYK ? 4 : r->kind == RAW_GREY ? 1 : 3) : NULL;
        if (!map && r->kind == RAW_CMYK) map = icc_inks();
        Finish f = { .r = r, .map = map };
        if (map || r->alpha) jobs_for((r->h + ROWS - 1) / ROWS, rows, &f);
        icc_close(map);
        if (r->turn >= 2 && r->turn <= 8 && (f.to = malloc((size_t)r->w * (size_t)r->h * 4)) != NULL) {
            int w = r->w;
            jobs_for(((r->turn > 4 ? r->w : r->h) + ROWS - 1) / ROWS, turn, &f);
            free(r->px);
            r->px = f.to;
            if (r->turn > 4) { r->w = r->h; r->h = w; }
        }
        *out = (Picture){ r->w, r->h, r->dpi >= 1 && r->dpi <= 9600 ? r->dpi : 0, r->px };
    } else free(r->px);
    sb_free(&r->icc);
    return ok;
}

void picture_free(Picture *p) { free(p->px); p->px = NULL; }

/* ---- which one ---- */

bool picture_read(const void *data, size_t n, Picture *out, const char **why)
{
    static const Decoder all[] = { decode_png, decode_jpeg, decode_tiff, decode_gif, decode_bmp, decode_webp };
    static const char *const marks[] = { "\x89PNG", "\xFF\xD8\xFF", NULL, "GIF8", "BM", "RIFF" };
    const u8 *p = data;
    memset(out, 0, sizeof *out);
    *why = "picture.error.kind";
    if (n >= 16 && (!memcmp(p, "\xFF\x0A", 2) || !memcmp(p, "\0\0\0\x0CJXL ", 8))) {
        Raw r = { 0 };
        *why = "picture.error.broken";
        return finish(&r, decode_jxl(p, n, &r), out);
    }
    for (int i = 0; i < COUNT(all); i++) {
        if (n < 16 || (marks[i] ? memcmp(p, marks[i], strlen(marks[i])) != 0 : memcmp(p, "II", 2) && memcmp(p, "MM", 2))) continue;
        Raw r = { 0 };
        *why = "picture.error.broken";
        return finish(&r, all[i](p, n, &r), out);
    }
    return false;
}

bool picture_read_dib(const void *data, size_t n, Picture *out)
{
    Raw r = { 0 };
    return finish(&r, decode_dib(data, n, 0, &r), out);
}

bool picture_read_file(const char *path, Picture *out, const char **why)
{
    ResourceView v;
    memset(out, 0, sizeof *out);
    *why = "picture.error.read";
    if (!resource_view(path, &v)) return false;
    bool ok = picture_read(v.p, v.n, out, why);
    resource_unview(&v);
    return ok;
}

bool picture_is_file(const char *path)
{
    const char *dot = strrchr(path, '.'), *all = PICTURE_PATTERNS;
    size_t n = dot ? strlen(dot) : 0;
    if (n < 2) return false;
    for (const char *s = all; (s = strchr(s, '.')) != NULL; s++) if (!_strnicmp(s, dot, n) && (s[n] == ';' || !s[n])) return true;
    return false;
}
