#include "doc/dab.h"

/* One as the pressure leaves it. Returns how far the next one goes. */
static float press(const Brush *b, float x, float y, float p, double way, WalkDab put, void *ctx)
{
    float size = b->by_size ? fmax2(b->size * p, fmin2(b->size, 1)) : b->size;
    if (put) put(ctx, x, y, size / 2, b->by_flow ? b->flow * p : b->flow, way);
    return fmax2(.5f, size * b->spacing);
}

void walk_to(Walk *w, const Brush *b, float x, float y, float pressure, WalkDab put, void *ctx)
{
    float p = fclamp(pressure, 0, 1);
    if (!w->has) {
        w->rest = 0;
        w->gone = b->way;
        press(b, x, y, p, w->gone, put, ctx);
    } else {
        float dx = x - w->x, dy = y - w->y, len = hypotf(dx, dy), t = 0;
        /* the distance between them changes with their size */
        while (len > 0) {
            float step = press(b, 0, 0, w->p + (p - w->p) * t / len, 0, NULL, NULL), left = (1 - w->rest) * step;
            if (t + left > len) { w->rest += (len - t) / step; break; }
            t += left;
            w->rest = 0;
            press(b, w->x + dx * t / len, w->y + dy * t / len, w->p + (p - w->p) * t / len, w->gone + t, put, ctx);
        }
        w->gone += len;
    }
    w->x = x;
    w->y = y;
    w->p = p;
    w->has = true;
}

bool dab_place(const Brush *b, const Stamp *s, const double m[static 9], float x, float y, float r, float alpha, double way, Dab *out)
{
    const float a = (float)m[0], c = (float)m[1], d = (float)m[3], e = (float)m[4], det = a * e - c * d;
    *out = (Dab){ .x = (float)(m[0] * x + m[1] * y + m[2]), .y = (float)(m[3] * x + m[4] * y + m[5]), .r = r * sqrtf(fabsf(det)), .alpha = alpha, .even = true };
    if (b->nib) {
        float f[4], k;
        sway_form(b->sway, way, fmax2(r, .5f), f, &k);
        /* and seen through where it is painted: there it may be turned, or the other way around */
        const float own[4] = { a * f[0] + c * f[2], a * f[1] + c * f[3], d * f[0] + e * f[2], d * f[1] + e * f[3] };
        if (!stamp_print(s, own, out->x, out->y, alpha * k, &out->print)) return false;
        out->r = fmax2(out->print.hx, out->print.hy);
        return true;
    }
    if (!(fabsf(det) > 1e-12f)) return false;
    float most = sqrtf((a * a + c * c + d * d + e * e + sqrtf((a * a + d * d - c * c - e * e) * (a * a + d * d - c * c - e * e) + 4 * (a * c + d * e) * (a * c + d * e))) / 2), whole = sqrtf(fabsf(det));
    if (most > whole * 1.001f) {
        out->even = false;
        out->back[0] = e / det * whole;
        out->back[1] = -c / det * whole;
        out->back[2] = -d / det * whole;
        out->back[3] = a / det * whole;
        out->r = r * whole;
        out->print.hx = r * hypotf(a, c) + 2;
        out->print.hy = r * hypotf(d, e) + 2;
    }
    return true;
}

/* What a tip paints there, and at its edge only on the part of the pixel that is inside. */
static inline float tip_at(const float *tip, float dist, float r, float outer)
{
    float t = fmin2(dist / r, 1) * TIP_TABLE;
    int i = (int)t;
    return (tip[i] + (tip[i + 1] - tip[i]) * (t - (float)i)) * fclamp(outer - dist, 0, 1);
}

void dab_cover(const Brush *b, const Stamp *s, const float *tip, const Dab *d, int ox, int oy, u16 *cover, int box[4])
{
    float r = fmax2(d->r, .5f), inner = fmin2(r * b->hardness, r - .5f), outer = r + .5f, soft = 1 / (outer - inner);
    float hx = b->nib || !d->even ? d->print.hx : outer, hy = b->nib || !d->even ? d->print.hy : outer;
    int x0 = imax(0, (int)floorf(d->x - hx) - ox), x1 = imin(TILE, (int)ceilf(d->x + hx) - ox);
    int y0 = imax(0, (int)floorf(d->y - hy) - oy), y1 = imin(TILE, (int)ceilf(d->y + hy) - oy);
    if (x0 >= x1 || y0 >= y1) return;
    if (b->nib) for (int y = y0; y < y1; y++) stamp_row(s, &d->print, x0 + ox, y + oy, x1 - x0, cover + y * TILE + x0);
    else for (int y = y0; y < y1; y++) {
        float v = (float)(y + oy) + .5f - d->y;
        u16 *row = cover + y * TILE;
        for (int x = x0; x < x1; x++) {
            float dy = v, dx = (float)(x + ox) + .5f - d->x;
            if (!d->even) { float q = dx; dx = d->back[0] * q + d->back[1] * v; dy = d->back[2] * q + d->back[3] * v; }
            float dist = sqrtf(dx * dx + dy * dy);
            if (dist >= outer) continue;
            float k = b->tip.n ? 0 : fclamp((outer - dist) * soft, 0, 1);
            k = (b->tip.n ? tip_at(tip, dist, r, outer) : k * k * (3 - 2 * k)) * d->alpha;
            float c = (float)row[x];
            row[x] = (u16)(c + (65535 - c) * k + .5f);
        }
    }
    box[0] = imin(box[0], x0); box[1] = imin(box[1], y0);
    box[2] = imax(box[2], x1); box[3] = imax(box[3], y1);
}
