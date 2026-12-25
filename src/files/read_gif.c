/* GIF: its first image, on the whole of its screen. */
#include "files/decoder.h"

bool decode_gif(const u8 *p, size_t n, Raw *out)
{
    if (n < 13 || (memcmp(p, "GIF87a", 6) && memcmp(p, "GIF89a", 6))) return false;
    int sw = (int)get16l(p + 6), sh = (int)get16l(p + 8), clear = -1;
    size_t at = 13;
    const u8 *global = p + at;
    int colors = p[10] & 0x80 ? 2 << (p[10] & 7) : 0;
    at += (size_t)colors * 3;
    while (at < n) {
        int c = p[at++];
        if (c == 0x21 && at < n) {
            int label = p[at++];
            if (label == 0xF9 && at + 5 < n && p[at] >= 4 && (p[at + 1] & 1)) clear = p[at + 4];
            while (at < n && p[at]) at += (size_t)p[at] + 1;
            at++;
        } else if (c == 0x2C && at + 10 <= n) {
            int x0 = (int)get16l(p + at), y0 = (int)get16l(p + at + 2), w = (int)get16l(p + at + 4), h = (int)get16l(p + at + 6), flags = p[at + 8];
            const u8 *pal = global;
            at += 9;
            if (flags & 0x80) { pal = p + at; colors = 2 << (flags & 7); at += (size_t)colors * 3; }
            if (at >= n || !w || !h || !raw_room(out, imax(sw, x0 + w), imax(sh, y0 + h))) return false;
            int bits = p[at++];
            if (bits < 1 || bits > 8 || (size_t)(pal - p) + (size_t)colors * 3 > n) return false;
            StrBuf data = { 0 };
            while (at < n && p[at]) { size_t k = p[at++]; if (k > n - at) k = n - at; sb_add(&data, (const char *)p + at, k); at += k; }
            size_t size = (size_t)w * (size_t)h;
            u8 *px = mem_alloc(size);
            size_t got = lzw_read((const u8 *)data.s, data.n, bits, false, px, size);
            static const int first[4] = { 0, 4, 2, 1 }, step[4] = { 8, 8, 4, 2 };
            bool lace = flags & 0x40;
            size_t i = 0;
            for (int pass = 0; pass < (lace ? 4 : 1); pass++)
                for (int y = lace ? first[pass] : 0; y < h; y += lace ? step[pass] : 1)
                    for (int x = 0; x < w && i < got; x++, i++) {
                        int v = px[i];
                        if (v != clear && v < colors) out->px[(size_t)(y0 + y) * (size_t)out->w + (size_t)(x0 + x)] = argb(255, pal[v * 3], pal[v * 3 + 1], pal[v * 3 + 2]);
                    }
            out->alpha = true;
            mem_free(px);
            sb_free(&data);
            return got > 0;
        } else return false;
    }
    return false;
}
