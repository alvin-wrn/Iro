#include "gfx/raster.h"

/* Every edge leaves in each pixel the signed area to its right; adding them up
   along the row gives exact coverage, without sorting and without samples. */
static void edge(float *acc, int w, int h, Pt a, Pt b)
{
    if (a.y == b.y) return;
    float dir = 1;
    if (a.y > b.y) { Pt t = a; a = b; b = t; dir = -1; }
    float slope = (b.x - a.x) / (b.y - a.y);
    float x = a.x;
    if (a.y < 0) x -= a.y * slope;
    int y0 = imax(0, (int)floorf(a.y)), y1 = imin(h, (int)ceilf(b.y));
    for (int y = y0; y < y1; y++) {
        float *row = acc + (size_t)y * (size_t)(w + 2);
        float dy = fmin2((float)(y + 1), b.y) - fmax2((float)y, a.y);
        if (dy <= 0) continue;
        float next = x + slope * dy, d = dy * dir;
        float l = fmin2(x, next), r = fmax2(x, next);
        x = next;
        if (l < 0 || r > (float)w) {    /* what is out at the left covers all of the row, and only the rest is in its pixels */
            float all = r - l, out = r <= 0 ? 1 : l < 0 ? -l / all : 0, in_ = l >= (float)w ? 0 : (fmin2(r, (float)w) - fmax2(l, 0)) / fmax2(all, 1e-20f);
            row[0] += d * out;
            if (r <= 0 || in_ <= 0) continue;
            d *= in_;
            l = fmax2(l, 0);
            r = fmin2(r, (float)w);
        }
        float lf = floorf(l);
        int li = (int)lf, ri = (int)ceilf(r);
        if (ri <= li + 1) {
            float mid = (l + r) * .5f - lf;
            row[li] += d - d * mid;
            row[li + 1] += d * mid;
            continue;
        }
        float s = 1 / (r - l), first = 1 - (l - lf), a0 = .5f * s * first * first;
        float last = r - (float)ri + 1, am = .5f * s * last * last;
        row[li] += d * a0;
        if (ri == li + 2) row[li + 1] += d * (1 - a0 - am);
        else {
            float a1 = s * (1.5f - (l - lf));
            row[li + 1] += d * (a1 - a0);
            for (int i = li + 2; i < ri - 1; i++) row[i] += d * s;
            float a2 = a1 + (float)(ri - li - 3) * s;
            row[ri - 1] += d * (1 - a2 - am);
        }
        row[ri] += d * am;
    }
}

void raster_fill(const Path *p, float sx, float sy, float dx, float dy, Mask m)
{
    size_t n = (size_t)(m.w + 2) * (size_t)m.h;
    float *acc = mem_alloc(n * sizeof *acc);
    for (int i = 0; i < p->sub.n; i++) {
        Sub s = p->sub.v[i];
        if (s.n < 2) continue;
        const Pt *q = p->pt.v + s.first;
        Pt prev = { q[s.n - 1].x * sx + dx, q[s.n - 1].y * sy + dy };
        for (int k = 0; k < s.n; k++) {
            Pt c = { q[k].x * sx + dx, q[k].y * sy + dy };
            edge(acc, m.w, m.h, prev, c);
            prev = c;
        }
    }
    for (int y = 0; y < m.h; y++) {
        float sum = 0, *row = acc + (size_t)y * (size_t)(m.w + 2);
        u8 *o = m.px + (size_t)y * (size_t)m.stride;
        for (int x = 0; x < m.w; x++) {
            sum += row[x];
            float c = fabsf(sum);
            int v = (int)((c > 1 ? 1 : c) * 255 + .5f);
            if (v > o[x]) o[x] = (u8)v;
        }
    }
    mem_free(acc);
}

static void capsule(Pt a, Pt b, float half, Mask m)
{
    int x0 = imax(0, (int)floorf(fmin2(a.x, b.x) - half - 1)), x1 = imin(m.w, (int)ceilf(fmax2(a.x, b.x) + half + 1));
    int y0 = imax(0, (int)floorf(fmin2(a.y, b.y) - half - 1)), y1 = imin(m.h, (int)ceilf(fmax2(a.y, b.y) + half + 1));
    float vx = b.x - a.x, vy = b.y - a.y, len = vx * vx + vy * vy, inv = len > 0 ? 1 / len : 0;
    for (int y = y0; y < y1; y++) {
        u8 *o = m.px + (size_t)y * (size_t)m.stride;
        float py = (float)y + .5f - a.y;
        for (int x = x0; x < x1; x++) {
            float px = (float)x + .5f - a.x;
            float t = fclamp((px * vx + py * vy) * inv, 0, 1);
            float ex = px - vx * t, ey = py - vy * t;
            float c = half + .5f - sqrtf(ex * ex + ey * ey);
            if (c <= 0) continue;
            int v = (int)((c > 1 ? 1 : c) * 255 + .5f);
            if (v > o[x]) o[x] = (u8)v;
        }
    }
}

void raster_stroke(const Path *p, float width, float sx, float sy, float dx, float dy, Mask m)
{
    for (int i = 0; i < p->sub.n; i++) {
        Sub s = p->sub.v[i];
        const Pt *q = p->pt.v + s.first;
        int last = s.closed ? s.n : s.n - 1;
        for (int k = 0; k < imax(last, 1); k++) {
            Pt a = q[k], b = q[(k + 1) % s.n];
            capsule((Pt){ a.x * sx + dx, a.y * sy + dy }, (Pt){ b.x * sx + dx, b.y * sy + dy }, width / 2, m);
        }
    }
}
