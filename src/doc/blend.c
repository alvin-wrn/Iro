#include "doc/blend.h"
#include <immintrin.h>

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

/* ---- several pixels at a time, with the same result to the last bit ---- */

/* x * k / 255, rounded, in numbers of 16 bits. */
static inline __m128i scale16(__m128i x, __m128i k)
{
    x = _mm_add_epi16(_mm_mullo_epi16(x, k), _mm_set1_epi16(128));
    return _mm_srli_epi16(_mm_add_epi16(x, _mm_srli_epi16(x, 8)), 8);
}

static int normal_4(u32 *d, const u32 *s, int n, u32 opacity)
{
    const __m128i zero = _mm_setzero_si128(), full = _mm_set1_epi16(255), k = _mm_set1_epi16((short)opacity);
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        __m128i c = _mm_loadu_si128((const __m128i *)(s + i));
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(c, zero)) == 0xFFFF) continue;
        __m128i lo = _mm_unpacklo_epi8(c, zero), hi = _mm_unpackhi_epi8(c, zero);
        if (opacity < 255) { lo = scale16(lo, k); hi = scale16(hi, k); c = _mm_packus_epi16(lo, hi); }
        __m128i al = _mm_shufflehi_epi16(_mm_shufflelo_epi16(lo, 0xFF), 0xFF), ah = _mm_shufflehi_epi16(_mm_shufflelo_epi16(hi, 0xFF), 0xFF);
        __m128i u = _mm_loadu_si128((const __m128i *)(d + i));
        lo = scale16(_mm_unpacklo_epi8(u, zero), _mm_sub_epi16(full, al));
        hi = scale16(_mm_unpackhi_epi8(u, zero), _mm_sub_epi16(full, ah));
        _mm_storeu_si128((__m128i *)(d + i), _mm_add_epi32(c, _mm_packus_epi16(lo, hi)));
    }
    return i;
}

#define WIDE __attribute__((target("avx2")))
WIDE static inline __m256i scale16_wide(__m256i x, __m256i k)
{
    x = _mm256_add_epi16(_mm256_mullo_epi16(x, k), _mm256_set1_epi16(128));
    return _mm256_srli_epi16(_mm256_add_epi16(x, _mm256_srli_epi16(x, 8)), 8);
}

WIDE static int normal_8(u32 *d, const u32 *s, int n, u32 opacity)
{
    const __m256i zero = _mm256_setzero_si256(), full = _mm256_set1_epi16(255), k = _mm256_set1_epi16((short)opacity);
    int i = 0;
    for (; i + 8 <= n; i += 8) {
        __m256i c = _mm256_loadu_si256((const __m256i *)(s + i));
        if (_mm256_testz_si256(c, c)) continue;
        __m256i lo = _mm256_unpacklo_epi8(c, zero), hi = _mm256_unpackhi_epi8(c, zero);
        if (opacity < 255) { lo = scale16_wide(lo, k); hi = scale16_wide(hi, k); c = _mm256_packus_epi16(lo, hi); }
        __m256i al = _mm256_shufflehi_epi16(_mm256_shufflelo_epi16(lo, 0xFF), 0xFF), ah = _mm256_shufflehi_epi16(_mm256_shufflelo_epi16(hi, 0xFF), 0xFF);
        __m256i u = _mm256_loadu_si256((const __m256i *)(d + i));
        lo = scale16_wide(_mm256_unpacklo_epi8(u, zero), _mm256_sub_epi16(full, al));
        hi = scale16_wide(_mm256_unpackhi_epi8(u, zero), _mm256_sub_epi16(full, ah));
        _mm256_storeu_si256((__m256i *)(d + i), _mm256_add_epi32(c, _mm256_packus_epi16(lo, hi)));
    }
    return i;
}

static inline __m128 choose_4(__m128 which, __m128 yes, __m128 no) { return _mm_or_ps(_mm_and_ps(which, yes), _mm_andnot_ps(which, no)); }

/* one() for those that are plain sums. */
static inline __m128 one_4(Blend m, __m128 b, __m128 s)
{
    const __m128 zero = _mm_setzero_ps(), k1 = _mm_set1_ps(1), k2 = _mm_set1_ps(2), half = _mm_set1_ps(.5f);
    switch (m) {
    case BLEND_DARKEN: return _mm_min_ps(b, s);
    case BLEND_LIGHTEN: return _mm_max_ps(b, s);
    case BLEND_MULTIPLY: return _mm_mul_ps(b, s);
    case BLEND_SCREEN: return _mm_sub_ps(_mm_add_ps(b, s), _mm_mul_ps(b, s));
    case BLEND_LINEAR_BURN: return _mm_max_ps(zero, _mm_sub_ps(_mm_add_ps(b, s), k1));
    case BLEND_ADD: return _mm_min_ps(k1, _mm_add_ps(b, s));
    case BLEND_DIFFERENCE: return _mm_andnot_ps(_mm_set1_ps(-0.f), _mm_sub_ps(b, s));
    case BLEND_EXCLUSION: return _mm_sub_ps(_mm_add_ps(b, s), _mm_mul_ps(_mm_mul_ps(k2, b), s));
    default: {                          /* the two that turn at one half: of what is under, or of what is over */
        __m128 low = _mm_mul_ps(_mm_mul_ps(k2, b), s), high = _mm_sub_ps(k1, _mm_mul_ps(_mm_mul_ps(k2, _mm_sub_ps(k1, b)), _mm_sub_ps(k1, s)));
        return choose_4(_mm_cmple_ps(m == BLEND_OVERLAY ? b : s, half), low, high);
    }
    }
}

static bool plain(Blend m)
{
    return m == BLEND_DARKEN || m == BLEND_LIGHTEN || m == BLEND_MULTIPLY || m == BLEND_SCREEN || m == BLEND_LINEAR_BURN || m == BLEND_ADD
        || m == BLEND_DIFFERENCE || m == BLEND_EXCLUSION || m == BLEND_OVERLAY || m == BLEND_HARD_LIGHT;
}

static inline __m128 channel(__m128i v, int k) { return _mm_cvtepi32_ps(_mm_and_si128(_mm_srli_epi32(v, 8 * k), _mm_set1_epi32(255))); }

/* mixed(), four at a time. */
static inline int mixed_4(u32 *d, const u32 *s, int n, Blend m, u32 opacity)
{
    const __m128i zero = _mm_setzero_si128();
    const __m128 k255 = _mm_set1_ps(255), k1 = _mm_set1_ps(1), half = _mm_set1_ps(.5f);
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        __m128i c = _mm_loadu_si128((const __m128i *)(s + i)), u = _mm_loadu_si128((const __m128i *)(d + i));
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(c, zero)) == 0xFFFF) continue;
        if (opacity < 255) {
            const __m128i k = _mm_set1_epi16((short)opacity);
            c = _mm_packus_epi16(scale16(_mm_unpacklo_epi8(c, zero), k), scale16(_mm_unpackhi_epi8(c, zero), k));
        }
        __m128 sa = channel(c, 3), ba = channel(u, 3), as = _mm_div_ps(sa, k255), ab = _mm_div_ps(ba, k255);
        __m128 a = _mm_sub_ps(_mm_add_ps(as, ab), _mm_mul_ps(as, ab));
        __m128 only_s = _mm_mul_ps(as, _mm_sub_ps(k1, ab)), only_b = _mm_mul_ps(ab, _mm_sub_ps(k1, as)), both = _mm_mul_ps(as, ab);
        __m128i out = _mm_slli_epi32(_mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(a, k255), half)), 24);
        for (int k = 0; k < 3; k++) {
            __m128 cs = _mm_div_ps(channel(c, k), sa), cb = _mm_div_ps(channel(u, k), ba);
            __m128 v = _mm_add_ps(_mm_add_ps(_mm_mul_ps(only_s, cs), _mm_mul_ps(only_b, cb)), _mm_mul_ps(both, one_4(m, cb, cs)));
            v = _mm_min_ps(_mm_max_ps(v, _mm_setzero_ps()), a);
            out = _mm_or_si128(out, _mm_slli_epi32(_mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(v, k255), half)), 8 * k));
        }
        /* where there is nothing over it, it stays; where there is nothing under it, what is over */
        __m128i no_s = _mm_cmpeq_epi32(_mm_srli_epi32(c, 24), zero), no_b = _mm_cmpeq_epi32(_mm_srli_epi32(u, 24), zero);
        out = _mm_or_si128(_mm_and_si128(no_b, c), _mm_andnot_si128(no_b, out));
        out = _mm_or_si128(_mm_and_si128(no_s, u), _mm_andnot_si128(no_s, out));
        _mm_storeu_si128((__m128i *)(d + i), out);
    }
    return i;
}

void blend_row_plain(u32 *d, const u32 *s, int n, Blend m, u32 opacity)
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

void blend_row(u32 *d, const u32 *s, int n, Blend m, u32 opacity)
{
    if (!opacity) return;
    int done = m == BLEND_NORMAL ? __builtin_cpu_supports("avx2") ? normal_8(d, s, n, opacity) : normal_4(d, s, n, opacity) : plain(m) ? mixed_4(d, s, n, m, opacity) : 0;
    blend_row_plain(d + done, s + done, n - done, m, opacity);
}