/* The same formulas as render/d3d11/ui.hlsl, with short cuts for whole rows. */
#include "gfx/atlas.h"
#include "render/cpu/cpu.h"
#include <emmintrin.h>

static u32 premul(u32 c)
{
    u32 a = c >> 24;
    if (a == 255) return c;
    u32 rb = (c & 0xFF00FF) * a + 0x800080, g = (c >> 8 & 0xFF) * a + 0x80;
    rb = (rb + (rb >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF;
    g = (g + (g >> 8)) >> 8 & 0xFF;
    return a << 24 | rb | g << 8;
}

/* c * k / 255 for the four channels. */
static u32 scale(u32 c, u32 k)
{
    u32 rb = (c & 0xFF00FF) * k + 0x800080, ag = (c >> 8 & 0xFF00FF) * k + 0x800080;
    rb = (rb + (rb >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF;
    ag = (ag + (ag >> 8 & 0xFF00FF)) & 0xFF00FF00;
    return rb | ag;
}

static u32 over(u32 dst, u32 src) { return src + scale(dst, 255 - (src >> 24)); }

static void span(u32 *d, int n, u32 src)
{
    if (n <= 0 || !(src >> 24)) return;
    __m128i s = _mm_set1_epi32((int)src);
    int i = 0;
    if (src >> 24 == 255) {
        for (; i + 4 <= n; i += 4) _mm_storeu_si128((__m128i *)(d + i), s);
        for (; i < n; i++) d[i] = src;
        return;
    }
    __m128i zero = _mm_setzero_si128(), k = _mm_set1_epi16((short)(255 - (src >> 24))), half = _mm_set1_epi16(128);
    for (; i + 4 <= n; i += 4) {
        __m128i v = _mm_loadu_si128((const __m128i *)(d + i));
        __m128i lo = _mm_add_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(v, zero), k), half);
        __m128i hi = _mm_add_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(v, zero), k), half);
        lo = _mm_srli_epi16(_mm_add_epi16(lo, _mm_srli_epi16(lo, 8)), 8);
        hi = _mm_srli_epi16(_mm_add_epi16(hi, _mm_srli_epi16(hi, 8)), 8);
        _mm_storeu_si128((__m128i *)(d + i), _mm_add_epi8(_mm_packus_epi16(lo, hi), s));
    }
    for (; i < n; i++) d[i] = over(d[i], src);
}

static void cover(u32 *d, u32 src, float c)
{
    if (c <= 0) return;
    *d = over(*d, c >= 1 ? src : scale(src, (u32)(c * 255 + .5f)));
}

/* Distance to the edge of a rounded box; negative inside. */
static float box_distance(float px, float py, float hw, float hh, float r)
{
    float qx = fabsf(px) - hw + r, qy = fabsf(py) - hh + r;
    float ox = fmax2(qx, 0), oy = fmax2(qy, 0);
    return sqrtf(ox * ox + oy * oy) + fmin2(fmax2(qx, qy), 0) - r;
}

static float chan(u32 c, int sh) { return (float)(c >> sh & 0xFF); }

static u32 blend4(const u32 c[4], float u, float v)
{
    u32 out = 0;
    for (int sh = 0; sh < 32; sh += 8) {
        float t = chan(c[0], sh) + (chan(c[1], sh) - chan(c[0], sh)) * u;
        float b = chan(c[2], sh) + (chan(c[3], sh) - chan(c[2], sh)) * u;
        out |= (u32)(t + (b - t) * v + .5f) << sh;
    }
    return out;
}

static void draw_rect(u32 *px, int stride, IRect a, const Cmd *c)
{
    Rect r = c->r;
    float w = rect_w(r), h = rect_h(r), cx = (r.x0 + r.x1) / 2, cy = (r.y0 + r.y1) / 2;
    float rad = fmin2(c->radius, fmin2(w, h) / 2);
    bool flat = c->color[0] == c->color[1] && c->color[0] == c->color[2] && c->color[0] == c->color[3];
    u32 pm[4];
    for (int i = 0; i < 4; i++) pm[i] = premul(c->color[i]);
    for (int y = a.y0; y < a.y1; y++) {
        u32 *d = px + (size_t)y * (size_t)stride;
        float fy = (float)y + .5f;
        /* from sx0 to sx1 everything is covered */
        float in = fy < r.y0 + rad || fy > r.y1 - rad ? rad : 0;
        int sx0 = (int)ceilf(r.x0 + in), sx1 = (int)floorf(r.x1 - in);
        if (fy - r.y0 < .5f || r.y1 - fy < .5f) sx0 = sx1 = a.x1;
        sx0 = iclamp(sx0, a.x0, a.x1);
        sx1 = iclamp(sx1, sx0, a.x1);
        float v = fclamp((fy - r.y0) / h, 0, 1);
        for (int x = a.x0; x < a.x1; x++) {
            if (x == sx0 && sx1 > sx0) {
                if (flat) span(d + sx0, sx1 - sx0, pm[0]);
                else for (int k = sx0; k < sx1; k++) d[k] = over(d[k], blend4(pm, ((float)k + .5f - r.x0) / w, v));
                x = sx1 - 1;
                continue;
            }
            float cov = .5f - box_distance((float)x + .5f - cx, fy - cy, w / 2, h / 2, rad);
            if (cov > 0) cover(d + x, flat ? pm[0] : blend4(pm, fclamp(((float)x + .5f - r.x0) / w, 0, 1), v), cov);
        }
    }
}

static void draw_mask(u32 *px, int stride, IRect a, const Cmd *c)
{
    const u8 *at = atlas_pixels();
    int w = atlas_width(), ox = (int)c->uv.x0 - (int)c->r.x0, oy = (int)c->uv.y0 - (int)c->r.y0;
    u32 col = premul(c->color[0]);
    for (int y = a.y0; y < a.y1; y++) {
        const u8 *s = at + (size_t)(y + oy) * (size_t)w + ox;
        u32 *d = px + (size_t)y * (size_t)stride;
        for (int x = a.x0; x < a.x1; x++) if (s[x]) d[x] = over(d[x], s[x] == 255 ? col : scale(col, s[x]));
    }
}

static u32 mix(u32 a, u32 b, u32 t) { return scale(a, 255 - t) + scale(b, t); }

static void draw_image(u32 *px, int stride, IRect a, const Cmd *c)
{
    const Texture *t = texture_get(c->tex);
    if (!t || !t->px) return;
    float su = rect_w(c->uv) * (float)t->w / rect_w(c->r), sv = rect_h(c->uv) * (float)t->h / rect_h(c->r);
    const u32 *src = t->px;
    int w = t->w, h = t->h;
    for (int l = 1; l < t->levels && su >= 1.5f; l++) {
        src += (size_t)w * (size_t)h;
        w = imax(1, w / 2);
        h = imax(1, h / 2);
        su /= 2;
        sv /= 2;
    }
    float u0 = c->uv.x0 * (float)w, v0 = c->uv.y0 * (float)h;
    bool hard = c->a != 0 || (fabsf(su - 1) < 1e-4f && c->r.x0 == floorf(c->r.x0) && c->r.y0 == floorf(c->r.y0));
    for (int y = a.y0; y < a.y1; y++) {
        u32 *d = px + (size_t)y * (size_t)stride;
        float v = v0 + ((float)y + .5f - c->r.y0) * sv;
        float u = u0 + ((float)a.x0 + .5f - c->r.x0) * su;
        if (hard) {
            const u32 *row = src + (size_t)iclamp((int)floorf(v), 0, h - 1) * (size_t)w;
            for (int x = a.x0; x < a.x1; x++, u += su) {
                u32 s = row[iclamp((int)u, 0, w - 1)];
                d[x] = s >> 24 == 255 ? s : over(d[x], s);
            }
            continue;
        }
        v -= .5f;
        int iv = (int)floorf(v);
        u32 fv = (u32)((v - (float)iv) * 255);
        const u32 *r0 = src + (size_t)iclamp(iv, 0, h - 1) * (size_t)w, *r1 = src + (size_t)iclamp(iv + 1, 0, h - 1) * (size_t)w;
        for (int x = a.x0; x < a.x1; x++, u += su) {
            float uu = u - .5f;
            int iu = (int)floorf(uu), i0 = iclamp(iu, 0, w - 1), i1 = iclamp(iu + 1, 0, w - 1);
            u32 fu = (u32)((uu - (float)iu) * 255);
            u32 s = mix(mix(r0[i0], r0[i1], fu), mix(r1[i0], r1[i1], fu), fv);
            d[x] = s >> 24 == 255 ? s : over(d[x], s);
        }
    }
}

static void draw_shadow(u32 *px, int stride, IRect a, const Cmd *c)
{
    float cx = (c->r.x0 + c->r.x1) / 2, cy = (c->r.y0 + c->r.y1) / 2;
    float hw = rect_w(c->r) / 2 - c->a, hh = rect_h(c->r) / 2 - c->a;
    u32 col = premul(c->color[0]);
    for (int y = a.y0; y < a.y1; y++)
        for (int x = a.x0; x < a.x1; x++) {
            float t = fclamp(1 - box_distance((float)x + .5f - cx, (float)y + .5f - cy, hw, hh, c->radius) / c->a, 0, 1);
            cover(px + (size_t)y * (size_t)stride + x, col, t * t);
        }
}

static float ramp(float h, float shift)
{
    float t = h * 6 + shift;
    t -= 6 * floorf(t / 6);
    return fclamp(fabsf(t - 3) - 1, 0, 1);
}

static void draw_ring(u32 *px, int stride, IRect a, const Cmd *c)
{
    float cx = (c->r.x0 + c->r.x1) / 2, cy = (c->r.y0 + c->r.y1) / 2;
    float half = c->radius / 2, mid = rect_w(c->r) / 2 - half;
    bool hue = c->kind == CMD_HUE_RING, whole = hue || c->b >= 2 * IRO_PI - 1e-3f;
    float turn = c->a + c->b / 2, ct = cosf(turn), st = sinf(turn), ch = cosf(c->b / 2), sh = sinf(c->b / 2);
    u32 col = premul(c->color[0]);
    for (int y = a.y0; y < a.y1; y++)
        for (int x = a.x0; x < a.x1; x++) {
            float dx = (float)x + .5f - cx, dy = (float)y + .5f - cy, len = sqrtf(dx * dx + dy * dy);
            float d = fabsf(len - mid);
            if (d > half + .5f) continue;
            if (!whole) {
                /* turned so that the middle of the arc is straight up */
                float qx = fabsf(dx * ct + dy * st), qy = dx * st - dy * ct;
                if (ch * qx > sh * qy) d = hypotf(qx - sh * mid, qy - ch * mid);
            }
            u32 k = col;
            if (hue) {
                float h = atan2f(dx, -dy) / (2 * IRO_PI);
                k = 0xFF000000u | (u32)(ramp(h, 0) * 255 + .5f) << 16 | (u32)(ramp(h, 4) * 255 + .5f) << 8 | (u32)(ramp(h, 2) * 255 + .5f);
            }
            cover(px + (size_t)y * (size_t)stride + x, k, half + .5f - d);
        }
}

/* Of each row only the part near the line is looked at. */
static void draw_line(u32 *px, int stride, IRect a, const Cmd *c)
{
    float x0 = c->uv.x0, y0 = c->uv.y0, dx = c->uv.x1 - x0, dy = c->uv.y1 - y0, len2 = dx * dx + dy * dy, half = c->radius / 2;
    float reach = fabsf(dy) > 1e-3f ? (half + 1) * sqrtf(len2) / fabsf(dy) + 1 : 1e9f;
    u32 col = premul(c->color[0]);
    for (int y = a.y0; y < a.y1; y++) {
        u32 *d = px + (size_t)y * (size_t)stride;
        float fy = (float)y + .5f, mid = reach < 1e8f ? x0 + (fy - y0) * dx / dy : 0;
        int from = a.x0, to = a.x1;
        if (reach < 1e8f) {
            from = (int)fclamp(floorf(mid - reach), (float)a.x0, (float)a.x1);
            to = (int)fclamp(ceilf(mid + reach), (float)a.x0, (float)a.x1);
        }
        for (int x = from; x < to; x++) {
            float qx = (float)x + .5f - x0, qy = fy - y0, t = len2 > 0 ? fclamp((qx * dx + qy * dy) / len2, 0, 1) : 0;
            cover(d + x, col, fmin2(1, half + .5f - hypotf(qx - t * dx, qy - t * dy)));
        }
    }
}

static void draw_checker(u32 *px, int stride, IRect a, const Cmd *c)
{
    int size = imax(1, (int)c->a), ox = (int)c->r.x0, oy = (int)c->r.y0;
    u32 k[2] = { premul(c->color[0]), premul(c->color[1]) };
    for (int y = a.y0; y < a.y1; y++) {
        u32 *d = px + (size_t)y * (size_t)stride;
        int row = (y - oy) / size;
        for (int x = a.x0; x < a.x1;) {
            int col = (x - ox) / size, stop = imin(a.x1, ox + (col + 1) * size);
            span(d + x, stop - x, k[(row + col) & 1]);
            x = stop;
        }
    }
}

/* ---- what is turned ---- */

typedef struct { float x, y, dx, dy; int from, to; } Row;       /* in its box, at the middle of the pixel `from`, and what each one adds */

/* The part of a row that is in the box, or up to m from it. */
static Row row_of(const Cmd *c, IRect a, int y, float m)
{
    float ox = (float)a.x0 + .5f - c->uv.x0, oy = (float)y + .5f - c->uv.y0, k = c->radius, s = c->b;
    Row r = { ox * k + oy * s, oy * k - ox * s, k, -s, a.x0, a.x1 };
    const float at[2] = { r.x, r.y }, step[2] = { r.dx, r.dy }, size[2] = { c->uv.x1, c->uv.y1 };
    float lo = 0, hi = (float)(a.x1 - a.x0);
    for (int i = 0; i < 2; i++) {
        if (fabsf(step[i]) < 1e-6f) { if (at[i] < -m || at[i] > size[i] + m) hi = 0; continue; }
        float p = (-m - at[i]) / step[i], q = (size[i] + m - at[i]) / step[i];
        lo = fmax2(lo, floorf(fmin2(p, q)));
        hi = fmin2(hi, ceilf(fmax2(p, q)) + 1);
    }
    if (hi <= lo) { r.to = r.from; return r; }
    r.from = a.x0 + (int)lo;
    r.to = a.x0 + (int)hi;
    r.x += lo * r.dx;
    r.y += lo * r.dy;
    return r;
}

static float side(float d, bool soft) { return soft ? fclamp(d + .5f, 0, 1) : d >= -1e-3f; }

static void draw_turned_image(u32 *px, int stride, IRect a, const Cmd *c)
{
    const Texture *t = texture_get(c->tex);
    if (!t || !t->px) return;
    float edge = (float)c->color[1], bw = c->uv.x1, bh = c->uv.y1, su = c->part[0] * ((float)t->w - 2 * edge) / bw, sv = c->part[1] * ((float)t->h - 2 * edge) / bh;
    const u32 *src = t->px;
    int w = t->w, h = t->h;
    for (int l = 1; l < t->levels && su >= 1.5f; l++) {
        src += (size_t)w * (size_t)h;
        w = imax(1, w / 2);
        h = imax(1, h / 2);
        su /= 2;
        sv /= 2;
    }
    u32 soft = c->color[0];
    bool hard = c->a != 0;
    for (int y = a.y0; y < a.y1; y++) {
        u32 *d = px + (size_t)y * (size_t)stride;
        Row r = row_of(c, a, y, .5f);
        for (int x = r.from; x < r.to; x++) {
            float n = (float)(x - r.from), lx = r.x + n * r.dx, ly = r.y + n * r.dy;
            float k = side(lx, soft & 1) * side(ly, soft & 2) * side(bw - lx, soft & 4) * side(bh - ly, soft & 8);
            if (k <= 0) continue;
            float u = fclamp(lx, 0, bw) * su + edge, v = fclamp(ly, 0, bh) * sv + edge;
            u32 s;
            if (hard) s = src[(size_t)imin((int)v, h - 1) * (size_t)w + (size_t)imin((int)u, w - 1)];
            else {
                u -= .5f;
                v -= .5f;
                int iu = (int)floorf(u), iv = (int)floorf(v), i0 = iclamp(iu, 0, w - 1), i1 = iclamp(iu + 1, 0, w - 1);
                const u32 *r0 = src + (size_t)iclamp(iv, 0, h - 1) * (size_t)w, *r1 = src + (size_t)iclamp(iv + 1, 0, h - 1) * (size_t)w;
                u32 fu = (u32)((u - (float)iu) * 255);
                s = mix(mix(r0[i0], r0[i1], fu), mix(r1[i0], r1[i1], fu), (u32)((v - (float)iv) * 255));
            }
            if (k >= 1) d[x] = s >> 24 == 255 ? s : over(d[x], s); else cover(d + x, s, k);
        }
    }
}

static void draw_turned_fill(u32 *px, int stride, IRect a, const Cmd *c)
{
    float hw = c->uv.x1 / 2, hh = c->uv.y1 / 2;
    u32 col[2] = { premul(c->color[0]), premul(c->color[1]) };
    for (int y = a.y0; y < a.y1; y++) {
        u32 *d = px + (size_t)y * (size_t)stride;
        Row r = row_of(c, a, y, .5f);
        for (int x = r.from; x < r.to; x++) {
            float n = (float)(x - r.from), lx = r.x + n * r.dx, ly = r.y + n * r.dy;
            int cell = c->a != 0 ? (int)floorf(lx / c->a) + (int)floorf(ly / c->a) : 0;
            cover(d + x, col[cell & 1], .5f - box_distance(lx - hw, ly - hh, hw, hh, 0));
        }
    }
}

static void draw_turned_shadow(u32 *px, int stride, IRect a, const Cmd *c)
{
    float hw = c->uv.x1 / 2, hh = c->uv.y1 / 2;
    u32 col = premul(c->color[0]);
    for (int y = a.y0; y < a.y1; y++) {
        Row r = row_of(c, a, y, c->a);
        for (int x = r.from; x < r.to; x++) {
            float n = (float)(x - r.from), t = fclamp(1 - box_distance(r.x + n * r.dx - hw, r.y + n * r.dy - hh, hw, hh, 0) / c->a, 0, 1);
            cover(px + (size_t)y * (size_t)stride + x, col, t * t);
        }
    }
}

void cpu_draw(u32 *px, int stride, IRect area, const CmdList *lists, int nlists)
{
    for (int l = 0; l < nlists; l++)
        for (int i = 0; i < lists[l].n; i++) {
            const Cmd *c = &lists[l].v[i];
            Rect v = rect_and(c->r, c->clip);
            IRect a = { imax(area.x0, (int)floorf(v.x0)), imax(area.y0, (int)floorf(v.y0)),
                        imin(area.x1, (int)ceilf(v.x1)), imin(area.y1, (int)ceilf(v.y1)) };
            if (a.x0 >= a.x1 || a.y0 >= a.y1) continue;
            switch ((CmdKind)c->kind) {
            case CMD_RECT: draw_rect(px, stride, a, c); break;
            case CMD_MASK: draw_mask(px, stride, a, c); break;
            case CMD_IMAGE: draw_image(px, stride, a, c); break;
            case CMD_SHADOW: draw_shadow(px, stride, a, c); break;
            case CMD_ARC: case CMD_HUE_RING: draw_ring(px, stride, a, c); break;
            case CMD_CHECKER: draw_checker(px, stride, a, c); break;
            case CMD_LINE: draw_line(px, stride, a, c); break;
            case CMD_TURNED_IMAGE: draw_turned_image(px, stride, a, c); break;
            case CMD_TURNED_FILL: draw_turned_fill(px, stride, a, c); break;
            case CMD_TURNED_SHADOW: draw_turned_shadow(px, stride, a, c); break;
            }
        }
}
