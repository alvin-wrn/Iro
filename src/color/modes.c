#include "color/modes.h"
#include "color/space.h"

const char *const color_mode_ids[CM_COUNT] = { "rgb", "hsb", "cmyk", "gray", "bitmap" };

bool color_mode_changes(ColorMode m) { return m == CM_CMYK || m == CM_GRAY || m == CM_BITMAP; }

u8 color_grey(u32 c)
{
    float y = .2126f * srgb_to_linear((u8)(c >> 16)) + .7152f * srgb_to_linear((u8)(c >> 8)) + .0722f * srgb_to_linear((u8)c);
    return linear_to_srgb(y);
}

u32 color_mode_one(u32 c, ColorMode mode, Print print)
{
    u32 a = c & 0xFF000000u, g;
    switch (mode) {
    case CM_GRAY: g = color_grey(c); return a | g * 0x10101u;
    case CM_BITMAP: return a | (color_grey(c) >= 128 ? 0xFFFFFFu : 0);
    case CM_CMYK: return a | (print_proof(print, c) & 0xFFFFFF);
    default: return c;
    }
}

void color_mode_row(u32 *px, int n, ColorMode mode, Print print)
{
    if (!color_mode_changes(mode)) return;
    u32 last = 0, out = 0;              /* neighbours are often the same */
    for (int i = 0; i < n; i++) {
        u32 c = px[i], a = c >> 24;
        if (!a) continue;
        if (c == last) { px[i] = out; continue; }
        last = c;
        if (a < 255) {
            u32 v = a << 24;
            for (int sh = 0; sh < 24; sh += 8) v |= (u32)imin(255, (int)(((c >> sh & 255) * 255 + a / 2) / a)) << sh;
            c = v;
        }
        c = color_mode_one(c, mode, print);
        if (a < 255) {
            u32 v = a << 24;
            for (int sh = 0; sh < 24; sh += 8) v |= ((c >> sh & 255) * a + 127) / 255 << sh;
            c = v;
        }
        px[i] = out = c;
    }
}

void rgb_to_hsl(u32 c, float o[3], float before)
{
    float r = (float)(c >> 16 & 255) / 255, g = (float)(c >> 8 & 255) / 255, b = (float)(c & 255) / 255;
    float hi = fmax2(r, fmax2(g, b)), lo = fmin2(r, fmin2(g, b)), d = hi - lo;
    o[0] = before;
    o[2] = (hi + lo) / 2;
    o[1] = d > 0 ? d / (1 - fabsf(2 * o[2] - 1)) : 0;
    if (d > 0) {
        float h = hi == r ? (g - b) / d : hi == g ? 2 + (b - r) / d : 4 + (r - g) / d;
        o[0] = (h < 0 ? h + 6 : h) / 6;
    }
}

u32 hsl_to_rgb(const float v[3])
{
    static const float shift[3] = { 0, 4, 2 };
    float c = (1 - fabsf(2 * v[2] - 1)) * v[1];
    u32 out = 0xFF;
    for (int i = 0; i < 3; i++) {
        float k = fclamp(fabsf(fmodf(v[0] * 6 + shift[i], 6) - 3) - 1, 0, 1);
        out = out << 8 | (u32)(fclamp(v[2] + c * (k - .5f), 0, 1) * 255 + .5f);
    }
    return out;
}
