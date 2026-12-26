/* The curve a text goes along: from how far to where, and back. */
#include "media/typeset.h"

#define PIECES 24               /* of each stretch between two nodes */

typedef struct { double from, long_, a[2], b[2], way[2][2]; } Piece;
struct Rail { Piece *v; int n; double length; bool closed; };

static void unit(double v[2], const double other[2])
{
    double d = hypot(v[0], v[1]);
    if (d > 1e-9) { v[0] /= d; v[1] /= d; } else { v[0] = other[0]; v[1] = other[1]; }
}

Rail *rail_new(const Form *f)
{
    if (!f || !f->loops) return NULL;
    const FormLoop l = f->loop[0];
    const FormNode *node = f->node + l.first;
    Rail *r = mem_alloc(sizeof *r);
    r->closed = !l.open;
    r->v = mem_alloc((size_t)l.n * PIECES * sizeof *r->v);
    for (int i = 0; i < l.n - l.open; i++) {
        const FormNode *a = &node[i], *b = &node[(i + 1) % l.n];
        const double *p[4] = { a->p[NODE_AT], a->p[NODE_OUT], b->p[NODE_IN], b->p[NODE_AT] };
        double at[PIECES + 1][2], way[PIECES + 1][2];
        for (int k = 0; k <= PIECES; k++) {
            double t = (double)k / PIECES, u = 1 - t;
            for (int c = 0; c < 2; c++) {
                at[k][c] = u * u * u * p[0][c] + 3 * u * u * t * p[1][c] + 3 * u * t * t * p[2][c] + t * t * t * p[3][c];
                way[k][c] = u * u * (p[1][c] - p[0][c]) + 2 * u * t * (p[2][c] - p[1][c]) + t * t * (p[3][c] - p[2][c]);
            }
        }
        for (int k = 0; k < PIECES; k++) {
            const double line[2] = { at[k + 1][0] - at[k][0], at[k + 1][1] - at[k][1] }, d = hypot(line[0], line[1]);
            if (d < 1e-9) continue;
            const double straight[2] = { line[0] / d, line[1] / d };
            Piece *q = &r->v[r->n++];
            *q = (Piece){ .from = r->length, .long_ = d };
            memcpy(q->a, at[k], sizeof q->a);
            memcpy(q->b, at[k + 1], sizeof q->b);
            for (int e = 0; e < 2; e++) { memcpy(q->way[e], way[k + e], sizeof q->way[e]); unit(q->way[e], straight); }
            r->length += d;
        }
    }
    if (r->n) return r;
    rail_free(r);
    return NULL;
}

void rail_free(Rail *r) { if (r) { mem_free(r->v); mem_free(r); } }
double rail_length(const Rail *r) { return r->length; }

void rail_at(const Rail *r, double s, double p[2], double way[2])
{
    if (r->closed) { s = fmod(s, r->length); if (s < 0) s += r->length; }
    if (s < 0 || s > r->length) {               /* it goes on as it came */
        const Piece *q = s < 0 ? r->v : &r->v[r->n - 1];
        const double *from = s < 0 ? q->a : q->b, *w = q->way[s >= 0], d = s < 0 ? s : s - r->length;
        for (int c = 0; c < 2; c++) { way[c] = w[c]; p[c] = from[c] + w[c] * d; }
        return;
    }
    int a = 0, b = r->n - 1;
    while (a < b) { int m = (a + b + 1) / 2; if (r->v[m].from <= s) a = m; else b = m - 1; }
    const Piece *q = &r->v[a];
    double t = fmin(1, (s - q->from) / q->long_);
    for (int c = 0; c < 2; c++) {
        p[c] = q->a[c] + (q->b[c] - q->a[c]) * t;
        way[c] = q->way[0][c] + (q->way[1][c] - q->way[0][c]) * t;
    }
    unit(way, q->way[0]);
}

void rail_near(const Rail *r, double x, double y, double *along, double *away)
{
    double best = 1e300;
    *along = *away = 0;
    for (int i = 0; i < r->n; i++) {
        const Piece *q = &r->v[i];
        double dx = (q->b[0] - q->a[0]) / q->long_, dy = (q->b[1] - q->a[1]) / q->long_, t = (x - q->a[0]) * dx + (y - q->a[1]) * dy;
        if (t < 0 && (i || r->closed)) t = 0;
        if (t > q->long_ && (i + 1 < r->n || r->closed)) t = q->long_;
        double u = x - q->a[0] - dx * t, v = y - q->a[1] - dy * t, d = u * u + v * v;
        if (d >= best) continue;
        best = d;
        *along = q->from + t;
        *away = dx * v - dy * u < 0 ? -sqrt(d) : sqrt(d);
    }
}
