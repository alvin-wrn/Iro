#include "doc/peaks.h"
#include "core/scatter.h"
#include "jobs/jobs.h"

#define TIP .2                          /* as in the plane of a halo */
#define NEAR_ .55f                      /* of its reach: closer than this, one more point would say the same */
#define USUAL 12

/* ---- where they go ---- */

/* How far each point that paints is from one that does not, about: in tenths of a point. */
static int *depths(const Nib *n)
{
    int w = n->w + 2, h = n->h + 2, *d = mem_alloc((size_t)w * (size_t)h * sizeof *d);
    for (int y = 0; y < n->h; y++) for (int x = 0; x < n->w; x++) if (n->at[y * n->w + x]) d[(y + 1) * w + x + 1] = 1 << 28;
    for (int y = 1; y < h - 1; y++) for (int x = 1; x < w - 1; x++) {
        int *o = &d[y * w + x];
        *o = imin(*o, imin(imin(o[-1], o[-w]) + 10, imin(o[-w - 1], o[-w + 1]) + 14));
    }
    for (int y = h - 2; y > 0; y--) for (int x = w - 2; x > 0; x--) {
        int *o = &d[y * w + x];
        *o = imin(*o, imin(imin(o[1], o[w]) + 10, imin(o[w + 1], o[w - 1]) + 14));
    }
    return d;
}

static void put(Peaks *p, float x, float y) { if (p->n < PEAKS_MOST) p->at[p->n++] = (Peak){ x, y, 0 }; }

typedef struct { int x, y, depth, many; } Piece;

static int by_many(const void *a, const void *b) { return ((const Piece *)b)->many - ((const Piece *)a)->many; }

/* The deepest place of each piece; of those that are as deep, the one nearest to the middle of the piece. */
static void middles(Peaks *p, const Nib *n, const int *depth)
{
    int size = n->w * n->h;
    bool *seen = mem_alloc((size_t)size * sizeof *seen);
    VEC(int) cells = { 0 };
    VEC(Piece) all = { 0 };
    for (int i = 0; i < size; i++) {
        if (seen[i] || !n->at[i]) continue;
        double sx = 0, sy = 0, best = 0;
        Piece one = { 0 };
        cells.n = 0;
        seen[i] = true;
        vec_push(&cells, i);
        for (int k = 0; k < cells.n; k++) {
            int cx = cells.v[k] % n->w, cy = cells.v[k] / n->w;
            sx += cx;
            sy += cy;
            for (int py = imax(0, cy - 1); py <= imin(n->h - 1, cy + 1); py++) for (int px = imax(0, cx - 1); px <= imin(n->w - 1, cx + 1); px++) {
                int q = py * n->w + px;
                if (!seen[q] && n->at[q]) { seen[q] = true; vec_push(&cells, q); }
            }
        }
        one.many = cells.n;
        for (int k = 0; k < cells.n; k++) {
            int cx = cells.v[k] % n->w, cy = cells.v[k] / n->w, d = depth[(cy + 1) * (n->w + 2) + cx + 1];
            double off = hypot(cx - sx / cells.n, cy - sy / cells.n);
            if (d > one.depth || (d == one.depth && off < best - 1e-9)) { one.depth = d; one.x = cx; one.y = cy; best = off; }
        }
        vec_push(&all, one);
    }
    if (all.n) qsort(all.v, (size_t)all.n, sizeof *all.v, by_many);
    for (int i = 0; i < all.n; i++) put(p, (float)all.v[i].x + .5f, (float)all.v[i].y + .5f);
    vec_free(&cells);
    vec_free(&all);
    mem_free(seen);
}

void peaks_find(Peaks *p, Nib *n)
{
    Nib *old = p->base;
    p->base = nib_ref(n);
    nib_free(old);
    p->n = 0;
    if (n->reach <= 0) return;
    int *depth = depths(n);
    middles(p, n, depth);
    mem_free(depth);
    /* then each time the place that is farthest from all of them: those are its ends */
    while (p->n < USUAL) {
        float best = n->reach * NEAR_, most = 0;
        int x = -1, y = 0;
        for (int cy = 0; cy < n->h; cy++) for (int cx = 0; cx < n->w; cx++) {
            if (!n->at[cy * n->w + cx]) continue;
            float least = 1e9f, sum = 0;
            for (int i = 0; i < p->n; i++) { float d = hypotf((float)cx + .5f - p->at[i].x, (float)cy + .5f - p->at[i].y); least = fmin2(least, d); sum += d; }
            /* among those that are about as far, the one opposite to the others */
            if (least > best * 1.03f || (least > best * .97f && sum > most * 1.0001f && x >= 0)) { best = fmax2(best, least); most = sum; x = cx; y = cy; }
        }
        if (x < 0) break;
        put(p, (float)x + .5f, (float)y + .5f);
    }
}

void peaks_free(Peaks *p) { nib_free(p->base); memset(p, 0, sizeof *p); }

bool peaks_move(Peaks *p, Nib *n)
{
    const Nib *b = p->base;
    if (!b || b->w != n->w || b->h != n->h) return false;
    for (int i = 0; i < n->w * n->h; i++) if (!n->at[i] != !b->at[i]) return false;
    nib_ref(n);
    nib_free(p->base);
    p->base = n;
    for (int i = 0; i < p->n; i++) p->at[i].by = 0;
    return true;
}

/* ---- what they do ---- */

typedef struct { const Peaks *p; Scatter *s; Nib *to; } Run;

static Scatter *scatter_of(const Peaks *p)
{
    float at[PEAKS_MOST][2], k = 1 / fmax2(1e-3f, p->base->reach);
    for (int i = 0; i < p->n; i++) { at[i][0] = p->at[i].x * k; at[i][1] = p->at[i].y * k; }
    return scatter_new((const float (*)[2])at, p->n, TIP);
}

static float more(const Peaks *p, const Scatter *s, float x, float y)
{
    float w[PEAKS_MOST], room[PEAKS_MOST + 1], sum = 0, k = 1 / fmax2(1e-3f, p->base->reach);
    scatter_at(s, x * k, y * k, w, room);
    for (int i = 0; i < p->n; i++) sum += w[i] * p->at[i].by;
    return sum;
}

static float was(const Peaks *p, float x, float y)
{
    const Nib *b = p->base;
    return (float)b->at[iclamp((int)y, 0, b->h - 1) * b->w + iclamp((int)x, 0, b->w - 1)] / 255;
}

float peaks_value(const Peaks *p, int i) { return fclamp(was(p, p->at[i].x, p->at[i].y) + p->at[i].by, 0, 1); }
void peaks_set(Peaks *p, int i, float v) { p->at[i].by = fclamp(v, 0, 1) - was(p, p->at[i].x, p->at[i].y); }

int peaks_add(Peaks *p, float x, float y)
{
    const Nib *b = p->base;
    if (!b || p->n == PEAKS_MOST || x < 0 || y < 0 || x >= (float)b->w || y >= (float)b->h || was(p, x, y) <= 0) return -1;
    for (int i = 0; i < p->n; i++) if (hypotf(p->at[i].x - x, p->at[i].y - y) < .02f * b->reach) return i;
    float by = 0;
    if (p->n) { Scatter *s = scatter_of(p); by = more(p, s, x, y); scatter_free(s); }
    p->at[p->n] = (Peak){ x, y, by };
    return p->n++;
}

void peaks_drop(Peaks *p, int i)
{
    memmove(&p->at[i], &p->at[i + 1], (size_t)(--p->n - i) * sizeof *p->at);
}

static void row(int y, void *ctx)
{
    const Run *r = ctx;
    const Nib *b = r->p->base;
    for (int x = 0; x < b->w; x++) {
        u8 v = b->at[y * b->w + x];
        if (v) r->to->at[y * b->w + x] = (u8)iclamp((int)lroundf((float)v + more(r->p, r->s, (float)x + .5f, (float)y + .5f) * 255), 1, 255);
    }
}

Nib *peaks_nib(const Peaks *p)
{
    const Nib *b = p->base;
    bool same = true;
    for (int i = 0; i < p->n; i++) same &= p->at[i].by == 0;
    if (same) return nib_ref(p->base);
    Nib *n = nib_new(b->w, b->h);
    Run r = { p, scatter_of(p), n };
    jobs_for(b->h, row, &r);
    scatter_free(r.s);
    n->cx = b->cx;                      /* they come from the silhouette, and it is the same */
    n->cy = b->cy;
    n->reach = b->reach;
    return n;
}

void nib_sketch(Nib *n, NibFigure f, int x0, int y0, int x1, int y1, bool paint, bool full, int mirror)
{
    Nib *flat = nib_new(n->w, n->h);
    int size = n->w * n->h;
    for (int i = 0; i < size; i++) flat->at[i] = n->at[i] ? 255 : 0;
    nib_draw(flat, f, x0, y0, x1, y1, paint ? 255 : 0, full, mirror);
    for (int i = 0; i < size; i++) n->at[i] = !paint ? (u8)imin(n->at[i], flat->at[i]) : n->at[i] ? n->at[i] : flat->at[i];
    n->cx = flat->cx;
    n->cy = flat->cy;
    n->reach = flat->reach;
    nib_free(flat);
}
