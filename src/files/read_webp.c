/* WebP: with loss, without it, with what is transparent apart, and the first
   picture of those that move, at its place. */
#include "files/decoder.h"
#include "files/webp.h"

/* What is transparent of a picture with loss. */
static bool alpha(const u8 *p, size_t n, int w, int h, u32 *px, int stride)
{
    if (n < 2) return false;
    int way = p[0] & 3, guess = p[0] >> 2 & 3;
    size_t all = (size_t)w * (size_t)h;
    u8 *a = malloc(all);
    if (!a) return false;
    bool ok = way < 2;
    if (way == 0) { memset(a, 255, all); memcpy(a, p + 1, n - 1 < all ? n - 1 : all); }
    else if (ok) {
        u32 *t = malloc(all * 4);
        ok = t && vp8l_read_bare(p + 1, n - 1, w, h, t);
        for (size_t i = 0; ok && i < all; i++) a[i] = (u8)(t[i] >> 8);
        free(t);
    }
    for (int y = 0; ok && y < h; y++) {
        u8 *r = a + (size_t)y * (size_t)w, *up = r - w;
        for (int x = 0; guess && x < w; x++) {
            int v = !x && !y ? 0 : !y ? r[x - 1] : !x ? up[0] : guess == 1 ? r[x - 1] : guess == 2 ? up[x] : iclamp(r[x - 1] + up[x] - up[x - 1], 0, 255);
            r[x] = (u8)(r[x] + v);
        }
        u32 *o = px + (size_t)y * (size_t)stride;
        for (int x = 0; x < w; x++) o[x] = (o[x] & 0xFFFFFF) | (u32)r[x] << 24;
    }
    free(a);
    return ok;
}

bool decode_webp(const u8 *p, size_t n, Raw *out)
{
    if (n < 20 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WEBP", 4)) return false;
    size_t at = 12;
    const u8 *a = NULL;
    size_t an = 0;
    int x0 = 0, y0 = 0;
    bool done = false, ok = false, moves = false;
    while (at + 8 <= n) {
        const u8 *id = p + at, *d = id + 8;
        size_t len = get32l(id + 4), room = n - at - 8;
        if (len > room) len = room;
        if (!memcmp(id, "VP8X", 4) && len >= 10 && !out->px) {
            if (!raw_room(out, (d[4] | d[5] << 8 | d[6] << 16) + 1, (d[7] | d[8] << 8 | d[9] << 16) + 1)) return false;
            out->alpha = (d[0] & 0x12) != 0;        /* one that moves may leave some of it empty */
        } else if (!memcmp(id, "ICCP", 4)) { out->icc.n = 0; sb_add(&out->icc, (const char *)d, len); }
        else if (!memcmp(id, "EXIF", 4)) { int k = len > 6 && !memcmp(d, "Exif\0", 6) ? 6 : 0; out->turn = exif_turn(d + k, len - (size_t)k); }
        else if (!memcmp(id, "ANMF", 4) && len >= 16 && !done) {
            x0 = (d[0] | d[1] << 8 | d[2] << 16) * 2;
            y0 = (d[3] | d[4] << 8 | d[5] << 16) * 2;
            moves = true;
            at += 8 + 16;                           /* and on with what is inside */
            continue;
        } else if (!memcmp(id, "ALPH", 4) && !done) { a = d; an = len; }
        else if ((!memcmp(id, "VP8 ", 4) || !memcmp(id, "VP8L", 4)) && !done) {
            int w, h;
            bool exact = id[3] == 'L', see = false;
            if (!(exact ? vp8l_size : vp8_size)(d, len, &w, &h)) return false;
            if (!out->px && !raw_room(out, w, h)) return false;
            if ((moves ? x0 > out->w - w || y0 > out->h - h : w != out->w || h != out->h)) return false;
            u32 *px = out->px + (size_t)y0 * (size_t)out->w + (size_t)x0;
            ok = exact ? vp8l_read(d, len, px, out->w, &see) : vp8_read(d, len, px, out->w);
            if (ok && !exact && a) see = alpha(a, an, w, h, px, out->w);
            out->alpha |= see;
            done = true;
        }
        at += 8 + len + (len & 1);
    }
    return ok;
}
