/* PNG (ISO 15948), every kind of pixel and interlaced too. */
#include "core/deflate.h"
#include "files/decoder.h"
#include "jobs/jobs.h"

typedef struct {
    int depth, kind, channels;
    u32 palette[256];
    int colors;
    int clear[3];               /* the colour that is transparent, or -1 */
    Raw *out;
} Png;

static u8 paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (u8)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

/* What each row says is how it differs from its neighbours. */
static void unfilter(u8 *rows, int h, size_t stride, int bpp)
{
    const u8 *up = NULL;
    for (int y = 0; y < h; y++, rows += stride + 1) {
        u8 *r = rows + 1;
        size_t b = (size_t)bpp;
        switch (rows[0]) {
        case 1: for (size_t i = b; i < stride; i++) r[i] = (u8)(r[i] + r[i - b]); break;
        case 2: if (up) for (size_t i = 0; i < stride; i++) r[i] = (u8)(r[i] + up[i]); break;
        case 3: for (size_t i = 0; i < stride; i++) r[i] = (u8)(r[i] + ((i >= b ? r[i - b] : 0) + (up ? up[i] : 0)) / 2); break;
        case 4: for (size_t i = 0; i < stride; i++) r[i] = (u8)(r[i] + paeth(i >= b ? r[i - b] : 0, up ? up[i] : 0, i >= b && up ? up[i - b] : 0)); break;
        }
        up = r;
    }
}

static int sample(const Png *g, const u8 *r, int i)
{
    if (g->depth == 8) return r[i];
    if (g->depth == 16) return (int)get16b(r + i * 2);
    int bit = i * g->depth;
    return r[bit >> 3] >> (8 - g->depth - (bit & 7)) & ((1 << g->depth) - 1);
}

static u32 pixel(const Png *g, const u8 *r, int x)
{
    int most = (1 << g->depth) - 1, v[4] = { 0 };
    for (int k = 0; k < g->channels; k++) v[k] = sample(g, r, x * g->channels + k);
    if (g->kind == 3) return v[0] < g->colors ? g->palette[v[0]] : 0xFF000000;
    bool grey = g->channels < 3, gone = v[0] == g->clear[0] && (grey || (v[1] == g->clear[1] && v[2] == g->clear[2]));
#define TO8(v) (g->depth == 8 ? (u32)(v) : g->depth == 16 ? to8((u32)(v)) : (u32)(v) * 255 / (u32)most)
    u32 a = gone ? 0 : g->channels == 2 || g->channels == 4 ? TO8(v[g->channels - 1]) : 255, l = TO8(v[0]);
    return grey ? argb(a, l, l, l) : argb(a, l, TO8(v[1]), TO8(v[2]));
}

typedef struct { const Png *g; const u8 *rows; size_t stride; int w, h, x0, y0, dx, dy; } Pass;
#define ROWS 64

static void place(int i, void *ctx)
{
    const Pass *p = ctx;
    const Png *g = p->g;
    for (int y = i * ROWS; y < imin(p->h, (i + 1) * ROWS); y++) {
        const u8 *r = p->rows + (size_t)y * (p->stride + 1) + 1;
        u32 *o = g->out->px + (size_t)(p->y0 + y * p->dy) * (size_t)g->out->w + p->x0;
        if (g->depth == 8 && g->kind == 6) for (int x = 0; x < p->w; x++, r += 4) o[x * p->dx] = argb(r[3], r[0], r[1], r[2]);
        else if (g->depth == 8 && g->kind == 2 && g->clear[0] < 0) for (int x = 0; x < p->w; x++, r += 3) o[x * p->dx] = argb(255, r[0], r[1], r[2]);
        else for (int x = 0; x < p->w; x++) o[x * p->dx] = pixel(g, r, x);
    }
}

static void profile(const u8 *p, size_t n, StrBuf *icc)
{
    size_t k = 0;
    while (k < n && p[k]) k++;                          /* its name */
    if (k + 4 > n) return;
    for (size_t cap = 1 << 16; cap <= 1 << 26; cap *= 4) {
        char *s = mem_alloc(cap);
        size_t got = inflate_some(s, cap, p + k + 4, n - k - 4);
        if (got < cap) { sb_add(icc, s, got); mem_free(s); return; }
        mem_free(s);
    }
}

bool decode_png(const u8 *p, size_t n, Raw *out)
{
    static const u8 channels[7] = { 1, 0, 3, 1, 2, 0, 4 };
    static const u8 adam[7][4] = { { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 }, { 0, 2, 2, 4 }, { 1, 0, 2, 2 }, { 0, 1, 1, 2 } };
    Png g = { .clear = { -1, -1, -1 }, .out = out };
    StrBuf z = { 0 };
    bool lace = false, ok = false;
    if (n < 33 || memcmp(p, "\x89PNG\r\n\x1A\n", 8)) return false;
    for (size_t at = 8; at + 12 <= n;) {
        u32 len = get32b(p + at);
        const u8 *kind = p + at + 4, *d = p + at + 8;
        size_t room = n - at - 12;
        if (len > room) { if (memcmp(kind, "IDAT", 4)) break; len = (u32)room; }
        if (!memcmp(kind, "IHDR", 4) && len >= 13) {
            g.depth = d[8];
            g.kind = d[9];
            lace = d[12] != 0;
            int k = g.depth;
            if (g.kind > 6 || !channels[g.kind] || !(k == 8 || (k == 16 && g.kind != 3) || ((k == 1 || k == 2 || k == 4) && (g.kind == 0 || g.kind == 3)))) break;
            g.channels = channels[g.kind];
            if (!(ok = raw_room(out, get32b(d), get32b(d + 4)))) break;
        } else if (!memcmp(kind, "PLTE", 4)) {
            g.colors = imin((int)len / 3, 256);
            for (int i = 0; i < g.colors; i++) g.palette[i] = argb(255, d[i * 3], d[i * 3 + 1], d[i * 3 + 2]);
        } else if (!memcmp(kind, "tRNS", 4)) {
            if (g.kind == 3) for (int i = 0; i < imin((int)len, g.colors); i++) g.palette[i] = (g.palette[i] & 0xFFFFFF) | (u32)d[i] << 24;
            else if (len >= (g.kind == 2 ? 6u : 2u)) for (int i = 0; i < (g.kind == 2 ? 3 : 1); i++) g.clear[i] = (int)get16b(d + i * 2);
            out->alpha = true;
        } else if (!memcmp(kind, "pHYs", 4) && len >= 9 && d[8] == 1) out->dpi = get32b(d) * .0254;
        else if (!memcmp(kind, "iCCP", 4)) profile(d, len, &out->icc);
        else if (!memcmp(kind, "eXIf", 4)) out->turn = exif_turn(d, len);
        else if (!memcmp(kind, "IDAT", 4)) sb_add(&z, (const char *)d, len);
        else if (!memcmp(kind, "IEND", 4)) break;
        at += (size_t)len + 12;
    }
    if (!ok || z.n < 3) { sb_free(&z); return false; }
    if (g.kind == 4 || g.kind == 6) out->alpha = true;
    if (g.channels < 3 && g.kind != 3) out->kind = RAW_GREY;

    int bits = g.depth * g.channels, bpp = imax(1, bits / 8);
    Pass pass[7];
    size_t total = 0, from[7];
    int count = lace ? 7 : 1;
    for (int i = 0; i < count; i++) {
        static const u8 whole[4] = { 0, 0, 1, 1 };
        const u8 *a = lace ? adam[i] : whole;
        Pass q = { .g = &g, .x0 = a[0], .y0 = a[1], .dx = a[2], .dy = a[3] };
        q.w = (out->w - q.x0 + q.dx - 1) / q.dx;
        q.h = (out->h - q.y0 + q.dy - 1) / q.dy;
        q.stride = ((size_t)q.w * (size_t)bits + 7) / 8;
        from[i] = total;
        if (q.w > 0 && q.h > 0) total += (q.stride + 1) * (size_t)q.h; else q.h = 0;
        pass[i] = q;
    }
    u8 *rows = calloc(total, 1);
    if (!rows) { sb_free(&z); return false; }
    size_t got = inflate_some(rows, total, z.s + 2, z.n - 2);
    sb_free(&z);
    for (int i = 0; i < count; i++) {
        Pass *q = &pass[i];
        q->rows = rows + from[i];
        /* only what came: the rest stays transparent */
        if (from[i] >= got || !q->h) continue;
        q->h = imin(q->h, (int)((got - from[i] + q->stride) / (q->stride + 1)));
        unfilter(rows + from[i], q->h, q->stride, bpp);
        jobs_for((q->h + ROWS - 1) / ROWS, place, q);
    }
    free(rows);
    if (got < total) out->alpha = true;
    return got > 0;
}
