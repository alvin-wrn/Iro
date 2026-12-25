/* BMP: all its headers, also what the clipboard calls a DIB. */
#include "files/decoder.h"

typedef struct { u32 mask; int shift, bits; } Field;

static Field field(u32 mask)
{
    Field f = { mask, 0, 0 };
    if (!mask) return f;
    while (!(mask >> f.shift & 1)) f.shift++;
    while (f.shift + f.bits < 32 && (mask >> (f.shift + f.bits) & 1)) f.bits++;
    return f;
}

static u32 value(Field f, u32 v)
{
    if (!f.bits) return 0;
    v = (v & f.mask) >> f.shift;
    if (f.bits >= 8) return v >> (f.bits - 8);
    return v * 255 / ((1u << f.bits) - 1);
}

/* Runs: a count and a colour, or a zero and an order. */
static void runs(const u8 *p, const u8 *end, int bits, int w, int h, u8 *out)
{
    int x = 0, y = 0;
#define PUT(v) do { if (x < w && y < h) out[(size_t)y * (size_t)w + (size_t)x] = (u8)(v); x++; } while (0)
    while (p + 2 <= end && y < h) {
        int n = *p++, v = *p++;
        if (n) { for (int i = 0; i < n; i++) PUT(bits == 8 ? v : i & 1 ? v & 15 : v >> 4); continue; }
        if (v == 0) { x = 0; y++; }
        else if (v == 1) return;
        else if (v == 2) { if (p + 2 > end) return; x += *p++; y += *p++; }
        else {
            int bytes = bits == 8 ? v : (v + 1) / 2;
            if (end - p < bytes) return;
            for (int i = 0; i < v; i++) PUT(bits == 8 ? p[i] : i & 1 ? p[i / 2] & 15 : p[i / 2] >> 4);
            p += (bytes + 1) & ~1;
            if (p > end) return;
        }
    }
}

bool decode_dib(const u8 *p, size_t n, size_t pixels, Raw *out)
{
    if (n < 16) return false;
    u32 head = get32l(p);
    bool old = head == 12;
    if (!old && (head < 40 || head > n || head > 1024)) return false;
    int w = old ? (int)get16l(p + 4) : (int)get32l(p + 4), h = old ? (int)(i16)get16l(p + 6) : (int)get32l(p + 8);
    int bits = (int)get16l(p + (old ? 10 : 14)), kind = old ? 0 : (int)get32l(p + 16);
    bool down = h < 0;
    if (h == INT32_MIN || w <= 0 || !h || !(bits == 1 || bits == 4 || bits == 8 || bits == 16 || bits == 24 || bits == 32)) return false;
    h = abs(h);
    if (kind == 6) kind = 3;
    if (kind && !(kind == 1 && bits == 8) && !(kind == 2 && bits == 4) && !(kind == 3 && bits >= 16)) return false;
    if (!old) out->dpi = get32l(p + 24) * .0254;
    size_t at = head;
    Field f[4] = { { 0 } };                             /* red, green, blue, alpha */
    if (bits == 16) { f[0] = field(0x7C00); f[1] = field(0x3E0); f[2] = field(0x1F); }
    else { f[0] = field(0xFF0000); f[1] = field(0xFF00); f[2] = field(0xFF); }
    if (kind == 3) {
        int masks = head >= 56 ? 4 : 3;
        if (n < 40 + 4 * (size_t)masks) return false;
        for (int i = 0; i < masks; i++) f[i] = field(get32l(p + 40 + 4 * i));
        if (head == 40) at += 12;
    }
    u32 pal[256] = { 0 };
    int colors = old ? 0 : (int)imin((int)get32l(p + 32), 1 << 16);
    if (bits <= 8) {
        if (colors <= 0 || colors > 1 << bits) colors = 1 << bits;
        size_t each = old ? 3 : 4;
        if (at + (size_t)colors * each > n) return false;
        for (int i = 0; i < colors; i++) { const u8 *c = p + at + (size_t)i * each; pal[i] = argb(255, c[2], c[1], c[0]); }
        at += (size_t)colors * each;
    } else if (colors > 0 && !pixels) at += (size_t)colors * 4;
    if (pixels) at = pixels;
    if (at >= n || !raw_room(out, w, h)) return false;
    if (head >= 124 && get32l(p + 56) == 0x4D424544) {  /* its own profile */
        size_t from = get32l(p + 112), size = get32l(p + 116);
        if (from < n && size <= n - from) sb_add(&out->icc, (const char *)p + from, size);
    }
    u8 *index = NULL;
    if (kind == 1 || kind == 2) { index = mem_alloc((size_t)w * (size_t)h); runs(p + at, p + n, bits, w, h, index); }
    size_t stride = ((size_t)w * (size_t)bits + 31) / 32 * 4;
    for (int y = 0; y < h; y++) {
        u32 *o = out->px + (size_t)(down ? y : h - 1 - y) * (size_t)w;
        if (index) { for (int x = 0; x < w; x++) o[x] = pal[index[(size_t)y * (size_t)w + (size_t)x]]; continue; }
        size_t from = at + stride * (size_t)y;
        if (from + ((size_t)w * (size_t)bits + 7) / 8 > n) break;
        const u8 *r = p + from;
        for (int x = 0; x < w; x++) {
            if (bits <= 8) { int b = x * bits; o[x] = pal[r[b >> 3] >> (8 - bits - (b & 7)) & ((1 << bits) - 1)]; continue; }
            if (bits == 24) { o[x] = argb(255, r[x * 3 + 2], r[x * 3 + 1], r[x * 3]); continue; }
            u32 v = bits == 16 ? get16l(r + x * 2) : get32l(r + x * 4);
            o[x] = argb(f[3].bits ? value(f[3], v) : 255, value(f[0], v), value(f[1], v), value(f[2], v));
        }
    }
    mem_free(index);
    out->alpha = f[3].bits > 0;
    if (out->alpha) {                       /* some say that they have transparency and leave it all at zero */
        size_t all = (size_t)w * (size_t)h;
        bool any = false;
        for (size_t i = 0; i < all && !any; i++) any = out->px[i] >> 24;
        for (size_t i = 0; i < all && !any; i++) out->px[i] |= 0xFF000000u;
        out->alpha = any;
    }
    return true;
}

bool decode_bmp(const u8 *p, size_t n, Raw *out)
{
    if (n < 30 || p[0] != 'B' || p[1] != 'M') return false;
    size_t at = get32l(p + 10);
    return decode_dib(p + 14, n - 14, at > 14 ? at - 14 : 0, out);
}
