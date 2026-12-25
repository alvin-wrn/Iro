#include "doc/compose.h"
#include "jobs/jobs.h"
#include <immintrin.h>

static bool seen(const Layer *l) { return !layer_unseen(l) && l->opacity > 0; }
static u32 strength(const Layer *l) { return (u32)(l->opacity * 255 + 50) / 100; }

/* A row of a layer, as its mask leaves it: that same one when it leaves it as it is. */
static const u32 *masked(const Cover *m, int tx, int ty, int at, const u32 *px, int n, u32 *room)
{
    const u8 *k = m ? cover_tile(m, tx, ty) : cover_full.v;
    if (!m || k == cover_full.v) return px;
    cover_row(room, px, k + at, n);
    return room;
}

static bool any(const Store *s, int tx, int ty)
{
    for (; s; s = s->under) if (store_get(s, tx, ty)) return true;
    return false;
}

/* A layer over that box of a tile, and first what goes under it. */
static void lay(const Layer *l, const Store *s, Blend how, int tx, int ty, const int b[4], u32 *out)
{
    u32 room[TILE];
    const Block *k = store_get(s, tx, ty);
    if (s->under) lay(l, s->under, s->under->how, tx, ty, b, out);
    if (!k) return;
    for (int y = b[1], at = y * TILE + b[0], n = b[2] - b[0]; y < b[3]; y++, at += TILE) blend_row(out + at, masked(layer_mask(l), tx, ty, at, k->px + at, n, room), n, how, strength(l));
}

void compose_layer(const Layer *l, int tx, int ty, const int b[4], u32 *out)
{
    const Cover *m = layer_mask(l);
    if (seen(l) && !(m && cover_none(m, tx, ty))) lay(l, layer_seen(l), l->blend, tx, ty, b, out);
}

bool compose_empty(const Canvas *c, int tx, int ty)
{
    for (int i = 0; i < c->layer.n; i++) {
        const Layer *l = &c->layer.v[i];
        if (seen(l) && any(layer_seen(l), tx, ty) && !(layer_mask(l) && cover_none(l->mask, tx, ty))) return false;
    }
    return true;
}

void compose_some(const Canvas *c, int from, int to, int tx, int ty, const int b[4], u32 *out)
{
    for (int i = from; i < to; i++) compose_layer(&c->layer.v[i], tx, ty, b, out);
}

/* ---- several together, without what is under them ---- */

static bool gathers(Blend b, bool opaque) { return b == BLEND_NORMAL || (opaque && (b == BLEND_MULTIPLY || b == BLEND_SCREEN)); }

bool compose_can_gather(const Layer *l, bool opaque)
{
    if (!gathers(l->blend, opaque)) return false;
    for (const Store *s = layer_seen(l); s; s = s->under) if (s->under && !gathers(s->under->how, opaque)) return false;
    return true;
}

/* x * k / 255 for each channel, rounded. */
static inline __m128i times4(__m128i x, __m128i k)
{
    const __m128i zero = _mm_setzero_si128(), half = _mm_set1_epi16(128);
    __m128i lo = _mm_add_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(x, zero), _mm_unpacklo_epi8(k, zero)), half);
    __m128i hi = _mm_add_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(x, zero), _mm_unpackhi_epi8(k, zero)), half);
    lo = _mm_srli_epi16(_mm_add_epi16(lo, _mm_srli_epi16(lo, 8)), 8);
    hi = _mm_srli_epi16(_mm_add_epi16(hi, _mm_srli_epi16(hi, 8)), 8);
    return _mm_packus_epi16(lo, hi);
}

static void gather_row(u32 *times, u32 *plus, const u32 *px, Blend how, u32 opacity)
{
    const __m128i ones = _mm_set1_epi8(-1), alpha = _mm_set1_epi32((int)0xFF000000), k = _mm_set1_epi8((char)opacity);
    for (int i = 0; i < TILE; i += 4) {
        __m128i s = _mm_loadu_si128((const __m128i *)(px + i)), a, f, *t = (__m128i *)(times + i), *p = (__m128i *)(plus + i);
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(s, _mm_setzero_si128())) == 0xFFFF) continue;
        if (opacity < 255) s = times4(s, k);
        a = _mm_srli_epi32(s, 24);
        a = _mm_or_si128(a, _mm_slli_epi32(a, 8));
        a = _mm_or_si128(a, _mm_slli_epi32(a, 16));
        f = _mm_sub_epi8(ones, how == BLEND_SCREEN ? s : a);
        if (how == BLEND_MULTIPLY) {
            f = _mm_adds_epu8(f, _mm_andnot_si128(alpha, s));
            s = _mm_and_si128(alpha, s);
        }
        _mm_storeu_si128(t, times4(_mm_loadu_si128(t), f));
        _mm_storeu_si128(p, _mm_adds_epu8(times4(_mm_loadu_si128(p), f), s));
    }
}

/* The same with twice as many at a time. */
#define WIDE __attribute__((target("avx2")))
WIDE static inline __m256i times8(__m256i x, __m256i k)
{
    const __m256i zero = _mm256_setzero_si256(), half = _mm256_set1_epi16(128);
    __m256i lo = _mm256_add_epi16(_mm256_mullo_epi16(_mm256_unpacklo_epi8(x, zero), _mm256_unpacklo_epi8(k, zero)), half);
    __m256i hi = _mm256_add_epi16(_mm256_mullo_epi16(_mm256_unpackhi_epi8(x, zero), _mm256_unpackhi_epi8(k, zero)), half);
    lo = _mm256_srli_epi16(_mm256_add_epi16(lo, _mm256_srli_epi16(lo, 8)), 8);
    hi = _mm256_srli_epi16(_mm256_add_epi16(hi, _mm256_srli_epi16(hi, 8)), 8);
    return _mm256_packus_epi16(lo, hi);
}

WIDE static void gather_wide(u32 *times, u32 *plus, const u32 *px, Blend how, u32 opacity)
{
    const __m256i ones = _mm256_set1_epi8(-1), alpha = _mm256_set1_epi32((int)0xFF000000), k = _mm256_set1_epi8((char)opacity);
    const __m256i zero = _mm256_setzero_si256(), each = _mm256_setr_epi8(3, 3, 3, 3, 7, 7, 7, 7, 11, 11, 11, 11, 15, 15, 15, 15, 3, 3, 3, 3, 7, 7, 7, 7, 11, 11, 11, 11, 15, 15, 15, 15);
    for (int i = 0; i < TILE; i += 8) {
        __m256i s = _mm256_loadu_si256((const __m256i *)(px + i)), f, *t = (__m256i *)(times + i), *p = (__m256i *)(plus + i);
        if (_mm256_movemask_epi8(_mm256_cmpeq_epi32(s, zero)) == -1) continue;
        if (opacity < 255) s = times8(s, k);
        f = _mm256_sub_epi8(ones, how == BLEND_SCREEN ? s : _mm256_shuffle_epi8(s, each));
        if (how == BLEND_MULTIPLY) {
            f = _mm256_adds_epu8(f, _mm256_andnot_si256(alpha, s));
            s = _mm256_and_si256(alpha, s);
        }
        _mm256_storeu_si256(t, times8(_mm256_loadu_si256(t), f));
        _mm256_storeu_si256(p, _mm256_adds_epu8(times8(_mm256_loadu_si256(p), f), s));
    }
}

static void gather(const Layer *l, const Store *s, Blend how, int tx, int ty, u32 *times, u32 *plus)
{
    u32 room[TILE];
    const Block *k = store_get(s, tx, ty);
    bool wide = __builtin_cpu_supports("avx2");
    if (s->under) gather(l, s->under, s->under->how, tx, ty, times, plus);
    for (int at = 0; k && at < TILE * TILE; at += TILE) (wide ? gather_wide : gather_row)(times + at, plus + at, masked(layer_mask(l), tx, ty, at, k->px + at, TILE, room), how, strength(l));
}

void compose_gather(const Canvas *c, int from, int to, int tx, int ty, u32 *times, u32 *plus)
{
    memset(times, 255, TILE * TILE * sizeof *times);
    memset(plus, 0, TILE * TILE * sizeof *plus);
    for (int i = from; i < to; i++) {
        const Layer *l = &c->layer.v[i];
        const Cover *m = layer_mask(l);
        if (seen(l) && !(m && cover_none(m, tx, ty))) gather(l, layer_seen(l), l->blend, tx, ty, times, plus);
    }
}

void compose_apply(u32 *px, const u32 *times, const u32 *plus, int n)
{
    u32 last[4] = { 0 }, t[4] = { 0 }, p[4] = { 0 };
    int i = 0;
    for (; i + 4 <= n; i += 4) _mm_storeu_si128((__m128i *)(px + i), _mm_adds_epu8(times4(_mm_loadu_si128((const __m128i *)(px + i)), _mm_loadu_si128((const __m128i *)(times + i))), _mm_loadu_si128((const __m128i *)(plus + i))));
    if (i == n) return;
    for (int k = i; k < n; k++) { last[k - i] = px[k]; t[k - i] = times[k]; p[k - i] = plus[k]; }
    _mm_storeu_si128((__m128i *)last, _mm_adds_epu8(times4(_mm_loadu_si128((const __m128i *)last), _mm_loadu_si128((const __m128i *)t)), _mm_loadu_si128((const __m128i *)p)));
    for (int k = i; k < n; k++) px[k] = last[k - i];
}

void compose_box(const Canvas *c, int tx, int ty, const int b[4], u32 *out, bool paper, ColorMode mode, Print print)
{
    int n = b[2] - b[0];
    u32 base = paper ? c->paper : 0;
    for (int y = b[1]; y < b[3]; y++) for (int x = b[0]; x < b[2]; x++) out[y * TILE + x] = base;
    compose_some(c, 0, c->layer.n, tx, ty, b, out);
    for (int y = b[1]; y < b[3]; y++) color_mode_row(out + y * TILE + b[0], n, mode, print);
}

/* ---- miniatures ---- */

#define SUB 3                   /* looks at so many by so many places for each pixel */

static void sample(const Store *s, u32 *row, int n, double step, int y)
{
    int ty = y / TILE, last = -1;
    const Block *b = NULL;
    for (int i = 0; i < n; i++) {
        int x = (int)((i + .5) * step), tx = x / TILE;
        if (tx != last) b = store_get(s, last = tx, ty);
        row[i] = b ? b->px[(y % TILE) * TILE + x % TILE] : 0;
    }
}

static void sample_mask(const Cover *m, u32 *row, int n, double step, int y)
{
    for (int i = 0; m && i < n; i++) {
        u8 k = (u8)cover_at(m, (int)((i + .5) * step), y);
        cover_row(row + i, row + i, &k, 1);
    }
}

static void small_layer(const Layer *l, const Store *s, Blend how, u32 *row, u32 *over, int n, double step, int y)
{
    if (s->under) small_layer(l, s->under, s->under->how, row, over, n, step, y);
    sample(s, over, n, step, y);
    sample_mask(layer_mask(l), over, n, step, y);
    blend_row(row, over, n, how, strength(l));
}

/* Is there anything of it in that row of tiles? */
static bool crosses(const Store *s, int ty)
{
    for (; s; s = s->under) for (int x = 0, y = ty - s->y0; y >= 0 && y < s->h && x < s->w; x++) if (s->at[y * s->w + x]) return true;
    return false;
}

typedef struct { const Canvas *c; const Store *one; int w, h; u32 *out; ColorMode mode; Print print; } Small;

static void small_row(int y, void *ctx)
{
    const Small *m = ctx;
    const Canvas *c = m->c;
    int w = m->w;
    u32 *row = mem_alloc((size_t)w * (SUB * 2 + 4) * sizeof *row), *over = row + w * SUB, (*sum)[4] = (u32 (*)[4])(over + w * SUB);
    double sx = (double)c->w / (w * SUB), sy = (double)c->h / (m->h * SUB);
    for (int j = 0; j < SUB; j++) {
        int at = imin(c->h - 1, (int)((y * SUB + j + .5) * sy));
        if (m->one) sample(m->one, row, w * SUB, sx, at);
        else {
            for (int i = 0; i < w * SUB; i++) row[i] = c->paper;
            for (int i = 0; i < c->layer.n; i++) {
                const Layer *l = &c->layer.v[i];
                if (seen(l) && crosses(layer_seen(l), at / TILE)) small_layer(l, layer_seen(l), l->blend, row, over, w * SUB, sx, at);
            }
            color_mode_row(row, w * SUB, m->mode, m->print);
        }
        for (int i = 0; i < w * SUB; i++) for (int k = 0; k < 4; k++) sum[i / SUB][k] += row[i] >> 8 * k & 255;
    }
    for (int i = 0; i < w; i++) {
        u32 v = 0;
        for (int k = 0; k < 4; k++) v |= (sum[i][k] + SUB * SUB / 2) / (SUB * SUB) << 8 * k;
        m->out[y * w + i] = v;
    }
    mem_free(row);
}

static void small(const Canvas *c, const Store *one, int w, int h, u32 *out, ColorMode mode, Print print)
{
    Small m = { c, one, w, h, out, mode, print };
    if (one) for (int y = 0; y < h; y++) small_row(y, &m);
    else jobs_for(h, small_row, &m);
}

static void thumb(const Canvas *c, const Store *one, u32 *out, ColorMode mode, Print print)
{
    int w, h;
    thumb_size(c->w, c->h, &w, &h);
    small(c, one, w, h, out, mode, print);
}

void compose_preview(const Canvas *c, int w, int h, u32 *out, ColorMode mode, Print print) { small(c, NULL, w, h, out, mode, print); }

void compose_thumb(const Canvas *c, u32 *out, ColorMode mode, Print print) { thumb(c, NULL, out, mode, print); }
void compose_layer_thumb(const Canvas *c, const Store *s, u32 *out) { thumb(c, s, out, CM_RGB, PRINT_COATED); }

void compose_mask_thumb(const Canvas *c, const Cover *m, u32 *out)
{
    int w, h;
    thumb_size(c->w, c->h, &w, &h);
    double sx = (double)c->w / (w * SUB), sy = (double)c->h / (h * SUB);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        u32 sum = 0;
        for (int k = 0; k < SUB * SUB; k++) sum += (u32)cover_at(m, (int)((x * SUB + k % SUB + .5) * sx), (int)((y * SUB + k / SUB + .5) * sy));
        out[y * w + x] = 0xFF000000u | (sum + SUB * SUB / 2) / (SUB * SUB) * 0x10101u;
    }
}

static void pick(const Layer *l, const Store *s, Blend how, int x, int y, u32 *v)
{
    if (s->under) pick(l, s->under, s->under->how, x, y, v);
    const Block *b = store_get(s, x / TILE, y / TILE);
    int at = (y % TILE) * TILE + x % TILE;
    u32 room;
    if (b) blend_row(v, masked(layer_mask(l), x / TILE, y / TILE, at, &b->px[at], 1, &room), 1, how, strength(l));
}

bool compose_pick(const Canvas *c, int x, int y, u32 *argb)
{
    if (x < 0 || y < 0 || x >= c->w || y >= c->h) return false;
    u32 v = c->paper;
    for (int i = 0; i < c->layer.n; i++) {
        const Layer *l = &c->layer.v[i];
        if (seen(l)) pick(l, layer_seen(l), l->blend, x, y, &v);
    }
    u32 a = v >> 24;
    if (a && a < 255)
        for (int sh = 0; sh < 24; sh += 8) v = (v & ~(255u << sh)) | (u32)imin(255, (int)(((v >> sh & 255) * 255 + a / 2) / a)) << sh;
    *argb = v;
    return true;
}
