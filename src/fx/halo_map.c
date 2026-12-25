/* Between scattered points each one weighs what a sum of cones with a round tip gives it: 1
   on itself, 0 on the others. What would be negative is taken as nothing and the rest is
   shared out again, so that no colour appears that was not in the points around; and the
   power leaves every point without a peak on it.

   Colour and opacity go each on its own from a point to the next: towards one that is not
   seen at all, what is around fades and also takes its colour. */
#include "fx/halo_map.h"

#define TIP .2                          /* how round the tip of each cone is */

static void apart(u32 c, float o[4]) { for (int k = 0; k < 4; k++) o[k] = (float)(c >> 8 * k & 255) / 255; }
static void premultiply(float o[4]) { for (int k = 0; k < 3; k++) o[k] *= o[3]; }

/* ---- rings ---- */

static int by_far(const void *a, const void *b) { float x = ((const HaloPoint *)a)->x, y = ((const HaloPoint *)b)->x; return (x > y) - (x < y); }

/* A curve that never goes past the points it joins. */
static void rings(HaloMap *m, const Fx *f)
{
    HaloPoint p[HALO_POINTS];
    float c[HALO_POINTS][4], slope[HALO_POINTS][4] = { { 0 } };
    int n = 0;
    memcpy(p, f->point, sizeof p);
    qsort(p, (size_t)f->points, sizeof *p, by_far);
    for (int i = 0; i < f->points; i++) { if (n && p[i].x - p[n - 1].x < 1e-4f) n--; p[n] = p[i]; apart(p[i].color, c[n++]); }
    for (int i = 1; i + 1 < n; i++) for (int k = 0; k < 4; k++) {
        float h0 = p[i].x - p[i - 1].x, h1 = p[i + 1].x - p[i].x, a = (c[i][k] - c[i - 1][k]) / h0, b = (c[i + 1][k] - c[i][k]) / h1;
        if (a * b > 0) slope[i][k] = 3 * (h0 + h1) / ((2 * h1 + h0) / a + (h1 + 2 * h0) / b);
    }
    for (int i = 0, k = 0; i < HALO_FINE + 2; i++) {
        float x = (float)i / HALO_FINE;
        while (k + 1 < n && p[k + 1].x < x) k++;
        if (x <= p[0].x || k + 1 >= n) { memcpy(m->mean[i], c[x <= p[0].x ? 0 : n - 1], sizeof c[0]); premultiply(m->mean[i]); continue; }
        float h = p[k + 1].x - p[k].x, t = (x - p[k].x) / h, u = 1 - t;
        for (int q = 0; q < 4; q++) m->mean[i][q] = c[k][q] * (1 + 2 * t) * u * u + slope[k][q] * h * t * u * u + c[k + 1][q] * t * t * (3 - 2 * t) - slope[k + 1][q] * h * t * t * u;
        premultiply(m->mean[i]);
    }
}

/* ---- scattered ---- */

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

/* Where a turn looks at: along the sides of a square standing on a corner. */
static void towards(int turn, float *x, float *y)
{
    float t = (float)turn * 4 / HALO_TURNS;
    int q = (int)t & 3;
    t -= floorf(t);
    float c = q == 0 ? 1 - t : q == 1 ? -t : q == 2 ? t - 1 : t, s = q == 0 ? t : q == 1 ? 1 - t : q == 2 ? -t : t - 1, r = hypotf(c, s);
    *x = c / r;
    *y = s / r;
}

static void scattered(HaloMap *m, const Fx *f)
{
    enum { MOST = HALO_POINTS * 4 };
    float (*at)[2] = mem_alloc(MOST * sizeof *at), (*c)[4] = mem_alloc(MOST * sizeof *c), *w = mem_alloc((MOST + 1) * 2 * sizeof *w), *base = w + MOST + 1;
    int n = 0;
    for (int i = 0; i < f->points; i++) {
        float own[4][2];
        for (int k = 0, copies = halo_copies(f, i, own); k < copies; k++) {
            int same = 0;
            while (same < n && (fabsf(at[same][0] - own[k][0]) > 1e-3f || fabsf(at[same][1] - own[k][1]) > 1e-3f)) same++;
            memcpy(at[same], own[k], sizeof *at);
            apart(f->point[i].color, c[same]);
            n = imax(n, same + 1);
        }
    }
    int all = n + 1;
    double *a = mem_alloc((size_t)all * (size_t)all * sizeof *a);
    float *g = mem_alloc((size_t)all * (size_t)all * sizeof *g);
    for (int i = 0; i < all; i++) for (int j = 0; j < all; j++) {
        double dx = i < n && j < n ? at[i][0] - at[j][0] : 0, dy = i < n && j < n ? at[i][1] - at[j][1] : 0;
        a[i * all + j] = i == n && j == n ? 0 : i == n || j == n ? 1 : sqrt(dx * dx + dy * dy + TIP * TIP);
    }
    bool ok = invert(a, all);
    for (int i = 0; i < all * all; i++) g[i] = (float)a[i];
    Even even = (Even)f->v[HALO_SYMMETRY];
    bool half_x = even == EVEN_BOTH || even == EVEN_SIDES, half_y = even == EVEN_BOTH || even == EVEN_UPDOWN;
    for (int turn = 0; turn < HALO_TURNS; turn++) {
        if ((half_x && turn > HALO_TURNS / 4 && turn < HALO_TURNS * 3 / 4) || (half_y && turn > HALO_TURNS / 2)) continue;
        float x, y;
        towards(turn, &x, &y);
        for (int s = 0; s < HALO_STEPS + 2; s++) {
            float *o = m->at[turn][s], r = fmin2(1, (float)s / HALO_STEPS), sum = 0;
            for (int i = 0; i < n; i++) { float dx = x * r - at[i][0], dy = y * r - at[i][1]; base[i] = sqrtf(dx * dx + dy * dy + (float)(TIP * TIP)); }
            base[n] = 1;
            memset(w, 0, (size_t)n * sizeof *w);
            for (int j = 0; j < all; j++) for (int i = 0; i < n; i++) w[i] += base[j] * g[j * all + i];
            float q[4] = { 0 };
            for (int i = 0; i < n; i++) {
                float k = !ok ? 1 : w[i] > 0 ? w[i] * sqrtf(w[i]) : 0;
                sum += k;
                for (int e = 0; e < 4; e++) q[e] += c[i][e] * k;
            }
            for (int e = 0; e < 4; e++) o[e] = sum > 0 ? q[e] / sum : 0;
            premultiply(o);
        }
    }
    for (int turn = 0; turn < HALO_TURNS; turn++) {
        int k = turn;
        if (half_y && k > HALO_TURNS / 2) k = HALO_TURNS - k;
        if (half_x && k > HALO_TURNS / 4 && k < HALO_TURNS * 3 / 4) k = (HALO_TURNS * 3 / 2 - k) % HALO_TURNS;
        if (k != turn) memcpy(m->at[turn], m->at[k], sizeof m->at[0]);
    }
    memcpy(m->at[HALO_TURNS], m->at[0], sizeof m->at[0]);
    for (int i = 0; i < HALO_FINE + 2; i++) {
        float s = fmin2(HALO_STEPS, (float)i * HALO_STEPS / HALO_FINE), t = s - floorf(s), *o = m->mean[i];
        memset(o, 0, sizeof m->mean[0]);
        for (int turn = 0; turn < HALO_TURNS; turn++) for (int e = 0; e < 4; e++) o[e] += (m->at[turn][(int)s][e] * (1 - t) + m->at[turn][(int)s + 1][e] * t) / HALO_TURNS;
    }
    mem_free(at);
    mem_free(c);
    mem_free(w);
    mem_free(a);
    mem_free(g);
}

void halo_map(HaloMap *m, const Fx *f)
{
    m->ring = !f->points || (Even)f->v[HALO_SYMMETRY] == EVEN_ALL;
    if (!f->points) memset(m->mean, 0, sizeof m->mean);
    else if (m->ring) rings(m, f);
    else scattered(m, f);
}

void halo_look(const HaloMap *m, float x, float y, float far_, float sure, float o[4])
{
    float s = fclamp(far_, 0, 1) * HALO_FINE;
    int i = (int)s;
    s -= (float)i;
    for (int k = 0; k < 4; k++) o[k] = m->mean[i][k] + (m->mean[i + 1][k] - m->mean[i][k]) * s;
    float all = fabsf(x) + fabsf(y);
    if (m->ring || sure <= 0 || all <= 0) return;
    float t = y / all;
    t = (x < 0 ? 2 - t : y < 0 ? 4 + t : t) * (HALO_TURNS / 4);
    int a = imin(HALO_TURNS - 1, (int)t);
    t -= (float)a;
    s = fclamp(far_, 0, 1) * HALO_STEPS;
    i = (int)s;
    s -= (float)i;
    for (int k = 0; k < 4; k++) {
        float u = m->at[a][i][k] + (m->at[a][i + 1][k] - m->at[a][i][k]) * s, v = m->at[a + 1][i][k] + (m->at[a + 1][i + 1][k] - m->at[a + 1][i][k]) * s;
        o[k] += (u + (v - u) * t - o[k]) * sure;
    }
}
