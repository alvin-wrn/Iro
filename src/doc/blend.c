#include "doc/blend.h"

const char *const blend_ids[BLEND_COUNT] = {
    "normal", "darken", "multiply", "colorburn", "linearburn", "lighten", "screen", "colordodge", "add",
    "overlay", "softlight", "hardlight", "difference", "exclusion", "hue", "saturation", "color", "luminosity",
};

Blend blend_find(const char *id)
{
    for (int i = 0; i < BLEND_COUNT; i++) if (!strcmp(blend_ids[i], id)) return (Blend)i;
    return BLEND_NORMAL;
}

int blend_group(Blend b)
{
    return b == BLEND_NORMAL ? 0 : b <= BLEND_LINEAR_BURN ? 1 : b <= BLEND_ADD ? 2 : b <= BLEND_HARD_LIGHT ? 3 : b <= BLEND_EXCLUSION ? 4 : 5;
}

/* Two channels at a time: x * k / 255, rounded. */
static inline u32 scale2(u32 x, u32 k)
{
    x = x * k + 0x800080;
    return (x + (x >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF;
}
static inline u32 scale4(u32 c, u32 k) { return scale2(c & 0xFF00FF, k) | scale2(c >> 8 & 0xFF00FF, k) << 8; }

/* ---- one channel at a time: b under, s over, from 0 to 1 ---- */

static inline float one(Blend m, float b, float s)
{
    switch (m) {
    case BLEND_DARKEN: return b < s ? b : s;
    case BLEND_LIGHTEN: return b > s ? b : s;
    case BLEND_MULTIPLY: return b * s;
    case BLEND_SCREEN: return b + s - b * s;
    case BLEND_COLOR_BURN: return b >= 1 ? 1 : s <= 0 ? 0 : 1 - fmin2(1, (1 - b) / s);
    case BLEND_COLOR_DODGE: return b <= 0 ? 0 : s >= 1 ? 1 : fmin2(1, b / (1 - s));
    case BLEND_LINEAR_BURN: return fmax2(0, b + s - 1);
    case BLEND_ADD: return fmin2(1, b + s);
    case BLEND_OVERLAY: return b <= .5f ? 2 * b * s : 1 - 2 * (1 - b) * (1 - s);
    case BLEND_HARD_LIGHT: return s <= .5f ? 2 * b * s : 1 - 2 * (1 - b) * (1 - s);
    case BLEND_SOFT_LIGHT:
        if (s <= .5f) return b - (1 - 2 * s) * b * (1 - b);
        return b + (2 * s - 1) * ((b <= .25f ? ((16 * b - 12) * b + 4) * b : sqrtf(b)) - b);
    case BLEND_DIFFERENCE: return fabsf(b - s);
    case BLEND_EXCLUSION: return b + s - 2 * b * s;
    default: return s;
    }
}

/* ---- the three together ---- */

static float lum(const float c[3]) { return .11f * c[0] + .59f * c[1] + .3f * c[2]; }
static float sat(const float c[3]) { return fmax2(c[0], fmax2(c[1], c[2])) - fmin2(c[0], fmin2(c[1], c[2])); }

static void set_lum(float c[3], float l)
{
    float d = l - lum(c);
    for (int i = 0; i < 3; i++) c[i] += d;
    float lo = fmin2(c[0], fmin2(c[1], c[2])), hi = fmax2(c[0], fmax2(c[1], c[2]));
    if (lo < 0) for (int i = 0; i < 3; i++) c[i] = l + (c[i] - l) * l / (l - lo);
    if (hi > 1) for (int i = 0; i < 3; i++) c[i] = l + (c[i] - l) * (1 - l) / (hi - l);
}

static void set_sat(float c[3], float s)
{
    float lo = fmin2(c[0], fmin2(c[1], c[2])), d = sat(c);
    for (int i = 0; i < 3; i++) c[i] = d > 0 ? (c[i] - lo) * s / d : 0;
}

static void three(Blend m, const float b[3], const float s[3], float o[3])
{
    const float *hue = m == BLEND_HUE || m == BLEND_COLOR ? s : b;
    memcpy(o, hue, 3 * sizeof *o);
    if (m == BLEND_HUE) set_sat(o, sat(b));
    if (m == BLEND_SATURATION) set_sat(o, sat(s));
    set_lum(o, lum(m == BLEND_LUMINOSITY ? s : b));
}

void blend_one(Blend m, const float b[3], const float s[3], float o[3])
{
    if (m >= BLEND_HUE) three(m, b, s, o);
    else for (int k = 0; k < 3; k++) o[k] = one(m, b[k], s[k]);
}

static void mixed(u32 *d, const u32 *src, int n, Blend m, u32 opacity)
{
    for (int i = 0; i < n; i++) {
        u32 s = src[i], b = d[i];
        if (!(s >> 24)) continue;
        if (opacity < 255) s = scale4(s, opacity);
        u32 sa = s >> 24, ba = b >> 24;
        if (!ba) { d[i] = s; continue; }
        if (!sa) continue;
        float as = (float)sa / 255, ab = (float)ba / 255, cs[3], cb[3], o[3];
        for (int k = 0; k < 3; k++) {
            cs[k] = (float)(s >> 8 * k & 255) / (float)sa;
            cb[k] = (float)(b >> 8 * k & 255) / (float)ba;
        }
        blend_one(m, cb, cs, o);
        float a = as + ab - as * ab;
        u32 out = (u32)(a * 255 + .5f) << 24;
        for (int k = 0; k < 3; k++) {
            float v = as * (1 - ab) * cs[k] + ab * (1 - as) * cb[k] + as * ab * o[k];
            out |= (u32)(fclamp(v, 0, a) * 255 + .5f) << 8 * k;
        }
        d[i] = out;
    }
}

void blend_row(u32 *d, const u32 *s, int n, Blend m, u32 opacity)
{
    if (!opacity) return;
    if (m != BLEND_NORMAL) { mixed(d, s, n, m, opacity); return; }
    for (int i = 0; i < n; i++) {
        u32 c = s[i];
        if (!c) continue;
        if (opacity < 255) c = scale4(c, opacity);
        u32 a = c >> 24;
        d[i] = a == 255 ? c : c + scale4(d[i], 255 - a);
    }
}
