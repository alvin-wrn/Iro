/* Each point weighs what a sum of cones with a round tip gives it: 1 on itself, 0 on the
   others. What would be negative is taken as nothing and the rest is shared out again, so
   that nothing appears that was not in the points around; and the power leaves every point
   without a peak on it. */
#include "core/scatter.h"

struct Scatter { int n; bool ok; float tip, (*at)[2], *g; };

/* In place; false when it has none. */
static bool invert(double *a, int n)
{
    int *row = mem_alloc((size_t)n * sizeof *row);
    bool ok = true;
    for (int i = 0; i < n && ok; i++) {
        int best = i;
        for (int j = i + 1; j < n; j++) if (fabs(a[j * n + i]) > fabs(a[best * n + i])) best = j;
        row[i] = best;
        if (fabs(a[best * n + i]) < 1e-12) { ok = false; break; }
        if (best != i) for (int k = 0; k < n; k++) { double t = a[i * n + k]; a[i * n + k] = a[best * n + k]; a[best * n + k] = t; }
        double d = 1 / a[i * n + i];
        a[i * n + i] = 1;
        for (int k = 0; k < n; k++) a[i * n + k] *= d;
        for (int j = 0; j < n; j++) {
            double q = a[j * n + i];
            if (j == i || q == 0) continue;
            a[j * n + i] = 0;
            for (int k = 0; k < n; k++) a[j * n + k] -= q * a[i * n + k];
        }
    }
    for (int i = n - 1; i >= 0 && ok; i--) if (row[i] != i) for (int j = 0; j < n; j++) { double t = a[j * n + i]; a[j * n + i] = a[j * n + row[i]]; a[j * n + row[i]] = t; }
    mem_free(row);
    return ok;
}

Scatter *scatter_new(const float (*at)[2], int n, double tip)
{
    Scatter *s = mem_alloc(sizeof *s);
    int all = n + 1;
    double *a = mem_alloc((size_t)all * (size_t)all * sizeof *a);
    s->n = n;
    s->tip = (float)(tip * tip);
    s->at = mem_alloc((size_t)all * sizeof *s->at);
    s->g = mem_alloc((size_t)all * (size_t)all * sizeof *s->g);
    if (n) memcpy(s->at, at, (size_t)n * sizeof *s->at);
    for (int i = 0; i < all; i++) for (int j = 0; j < all; j++) {
        double dx = i < n && j < n ? at[i][0] - at[j][0] : 0, dy = i < n && j < n ? at[i][1] - at[j][1] : 0;
        a[i * all + j] = i == n && j == n ? 0 : i == n || j == n ? 1 : sqrt(dx * dx + dy * dy + tip * tip);
    }
    s->ok = invert(a, all);
    for (int i = 0; i < all * all; i++) s->g[i] = (float)a[i];
    mem_free(a);
    return s;
}

void scatter_free(Scatter *s)
{
    if (!s) return;
    mem_free(s->at);
    mem_free(s->g);
    mem_free(s);
}

void scatter_at(const Scatter *s, float x, float y, float *restrict w, float *restrict room)
{
    int n = s->n, all = n + 1;
    float sum = 0;
    for (int i = 0; i < n; i++) { float dx = x - s->at[i][0], dy = y - s->at[i][1]; room[i] = sqrtf(dx * dx + dy * dy + s->tip); }
    room[n] = 1;
    memset(w, 0, (size_t)n * sizeof *w);
    for (int j = 0; j < all; j++) for (int i = 0; i < n; i++) w[i] += room[j] * s->g[j * all + i];
    for (int i = 0; i < n; i++) { w[i] = !s->ok ? 1 : w[i] > 0 ? w[i] * sqrtf(w[i]) : 0; sum += w[i]; }
    for (int i = 0; i < n; i++) w[i] = sum > 0 ? w[i] / sum : 0;
}
