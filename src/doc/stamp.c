#include "doc/stamp.h"
#include "doc/pieces.h"
#include "jobs/jobs.h"

#define LARGEST 4096                    /* beyond that it is only made larger */
#define SHARPEST 8192                   /* the same for curves: what they lose is seen sooner */

typedef struct { const Nib *nib; u16 *v; int n; float edge; const u8 *in; bool even; } Making;

static void draw_rows(int part, void *user)
{
    const Making *m = user;
    const Nib *nib = m->nib;
    float step = 2 * m->edge * nib->reach / (float)m->n;            /* points in each */
    for (int y = part * 16; y < imin(m->n, part * 16 + 16); y++) for (int x = 0; x < m->n; x++) {
        float px = nib->cx - m->edge * nib->reach + ((float)x + .5f) * step, py = nib->cy - m->edge * nib->reach + ((float)y + .5f) * step, g[2], k;
        float f = nib_field(nib, px, py, g, &k);
        float in = f <= 0 ? 0 : fclamp((f - NIB_EDGE) / (fmax2(hypotf(g[0], g[1]), .05f) * step) + .5f, 0, 1);
        m->v[y * m->n + x] = (u16)(in * k * 65535 + .5f);
    }
}

/* With curves, what is in them is known exactly. */
static void curved_rows(int part, void *user)
{
    const Making *m = user;
    const Nib *nib = m->nib;
    float step = 2 * m->edge * nib->reach / (float)m->n;
    for (int y = part * 16; y < imin(m->n, part * 16 + 16); y++) for (int x = 0; x < m->n; x++) {
        size_t i = (size_t)y * (size_t)m->n + (size_t)x;
        float k = 1;
        if (!m->in[i]) continue;
        if (!m->even && nib_field(nib, nib->cx - m->edge * nib->reach + ((float)x + .5f) * step, nib->cy - m->edge * nib->reach + ((float)y + .5f) * step, NULL, &k) <= 0) k = 1;
        m->v[i] = (u16)((float)m->in[i] * k * 257 + .5f);
    }
}

static void draw_curves(Nib *of, u16 *v, int n, float edge)
{
    double side = 2 * edge * nib_wide(of), k = n / side;
    u8 *in = mem_alloc((size_t)n * (size_t)n);
    bool even = true;
    for (int i = 0; i < of->w * of->h && even; i++) even = !of->at[i] || of->at[i] == 255;
    pieces_mask(of->form, k, (double)n / 2 - (of->x0 + of->cx * of->cell) * k, (double)n / 2 - (of->y0 + of->cy * of->cell) * k, (Mask){ in, n, n, n });
    jobs_for((n + 15) / 16, curved_rows, &(Making){ of, v, n, edge, in, even });
    mem_free(in);
}

float stamp_at(const Stamp *s, float x, float y)
{
    int n = s->levels ? s->n[0] : 0;
    float k = (float)n / (2 * s->edge), a = x * k + (float)n / 2 - .5f, b = y * k + (float)n / 2 - .5f;
    if (!n || !(a >= 0 && b >= 0 && a < (float)(n - 1) && b < (float)(n - 1))) return 0;
    const u16 *at = s->v[0] + (int)b * n + (int)a;
    a -= floorf(a);
    b -= floorf(b);
    return (((float)at[0] * (1 - a) + (float)at[1] * a) * (1 - b) + ((float)at[n] * (1 - a) + (float)at[n + 1] * a) * b) / 65535;
}

void stamp_free(Stamp *s)
{
    for (int i = 0; i < s->levels; i++) mem_free(s->v[i]);
    nib_free(s->of);
    memset(s, 0, sizeof *s);
}

void stamp_make(Stamp *s, Nib *of, float r)
{
    r = fmax2(r, .5f);
    if (s->of && fabsf(s->r - r) < r * .002f && nib_same(s->of, of)) return;
    stamp_free(s);
    s->of = nib_ref(of);
    s->r = r;
    if (of->reach <= 0) return;
    s->edge = 1.01f + 2 / fmin2(r, LARGEST / 4.f);
    int most = of->form ? SHARPEST : LARGEST;
    float seen = 2 * s->edge * r, fine = of->form ? 16 : 4 * s->edge * of->reach;       /* two at least in each point: less would miss some */
    int n = (int)ceilf(fmax2(seen, fine));
    if (seen < fine) { int k = 16; while (k < n) k *= 2; n = k; }
    else n = (n + 15) / 16 * 16;
    n = imin(n, most);
    s->n[0] = n;
    s->v[0] = mem_alloc((size_t)n * (size_t)n * sizeof(u16));
    if (of->form) draw_curves(of, s->v[0], n, s->edge);
    else jobs_for((n + 15) / 16, draw_rows, &(Making){ of, s->v[0], n, s->edge, NULL, false });
    for (s->levels = 1; s->levels < STAMP_LEVELS && n > 2 && n % 2 == 0; s->levels++, n /= 2) {
        const u16 *a = s->v[s->levels - 1];
        int half = n / 2;
        u16 *o = mem_alloc((size_t)half * (size_t)half * sizeof *o);
        for (int y = 0; y < half; y++) for (int x = 0; x < half; x++) {
            const u16 *p = a + (size_t)y * 2 * (size_t)n + x * 2;
            o[(size_t)y * (size_t)half + (size_t)x] = (u16)(((u32)p[0] + p[1] + p[n] + p[n + 1] + 2) / 4);
        }
        s->n[s->levels] = half;
        s->v[s->levels] = o;
    }
}

bool stamp_print(const Stamp *s, const float m[4], float x, float y, float alpha, Imprint *out)
{
    float det = m[0] * m[3] - m[1] * m[2], size = fabsf(det);
    if (!s->levels || !(size > 1e-4f) || alpha <= 0) return false;
    *out = (Imprint){ .x = x, .y = y, .alpha = alpha, .back = { m[3] / det, -m[1] / det, -m[2] / det, m[0] / det } };
    out->hx = 1.01f * hypotf(m[0], m[1]) + 1;
    out->hy = 1.01f * hypotf(m[2], m[3]) + 1;
    /* how many of its pixels go in one of the picture */
    float many = (float)s->n[0] / (2 * s->edge * sqrtf(size));
    while (out->level + 1 < s->levels && many > 1.6f) { many /= 2; out->level++; }
    return true;
}

void stamp_row(const Stamp *s, const Imprint *p, int x0, int y, int count, u16 *row)
{
    int n = s->n[p->level];
    const u16 *v = s->v[p->level];
    float k = (float)n / (2 * s->edge), dy = (float)y + .5f - p->y, dx = (float)x0 + .5f - p->x;
    float u = (p->back[0] * dx + p->back[1] * dy) * k + (float)n / 2 - .5f, w = (p->back[2] * dx + p->back[3] * dy) * k + (float)n / 2 - .5f;
    float du = p->back[0] * k, dw = p->back[2] * k, alpha = p->alpha / 65535;
    for (int i = 0; i < count; i++) {
        float a = u + du * (float)i, b = w + dw * (float)i;
        if (!(a >= 0 && b >= 0 && a < (float)(n - 1) && b < (float)(n - 1))) continue;      /* its edges are empty */
        int x = (int)a, q = (int)b;
        const u16 *at = v + q * n + x;
        a -= (float)x;
        b -= (float)q;
        float up = (float)at[0] + ((float)at[1] - (float)at[0]) * a, down = (float)at[n] + ((float)at[n + 1] - (float)at[n]) * a;
        float c = (float)row[i];
        row[i] = (u16)(c + (65535 - c) * (up + (down - up) * b) * alpha + .5f);
    }
}

void stamp_stroke(Stamp *s, const Brush *b, const float (*pt)[2], int points, u16 *out, int w, int h)
{
    if (!b->nib || points < 1) return;
    stamp_make(s, b->nib, b->size / 2 * sway_most(b->sway));
    float step = fmax2(.5f, b->size * b->spacing), rest = 0;
    double gone = 0;
    for (int i = 0; i < imax(1, points - 1); i++) {
        const float *a = pt[i], *e = pt[imin(i + 1, points - 1)];
        float len = hypotf(e[0] - a[0], e[1] - a[1]);
        for (; rest <= len; rest += step) {
            float t = len > 0 ? rest / len : 0, m[4], k;
            Imprint p;
            sway_form(b->sway, gone + rest, b->size / 2, m, &k);
            if (!stamp_print(s, m, a[0] + (e[0] - a[0]) * t, a[1] + (e[1] - a[1]) * t, b->flow * k, &p)) continue;
            int x0 = imax(0, (int)floorf(p.x - p.hx)), x1 = imin(w, (int)ceilf(p.x + p.hx));
            for (int y = imax(0, (int)floorf(p.y - p.hy)); x0 < x1 && y < imin(h, (int)ceilf(p.y + p.hy)); y++) stamp_row(s, &p, x0, y, x1 - x0, out + y * w + x0);
        }
        rest -= len;
        gone += len;
    }
}
