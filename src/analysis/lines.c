#include "analysis/lines.h"
#include "jobs/jobs.h"
#include <stdlib.h>

#define PI_ 3.14159265f
#define DEG (PI_ / 180)
#define FAINT .025f             /* an edge that is less than that is not one */
#define FULL .22f               /* and from there on it is seen as much as any */
#define TILT 15.f               /* degrees from lying or standing that still are that */

/* How far apart two directions are, in degrees: 0 to 90. */
static float apart(float a, float b) { float d = fmodf(fabsf(a - b), 180); return d > 90 ? 180 - d : d; }

/* ---- edges ---- */

typedef struct { float c, s, m; } Edge;             /* twice its angle, as a vector; and how strong it is */
typedef struct { const Look *l; const Dot *d; Edge *e; } Run;

static void edge_row(int y, void *ctx)
{
    const Run *r = ctx;
    int w = r->l->w, h = r->l->h;
    if (!y || y == h - 1) return;
    for (int x = 1; x < w - 1; x++) {
        const Dot *d = &r->d[y * w + x];
        float xx = 0, xy = 0, yy = 0;
        for (int i = 0; i < 4; i++) {
            float gx = (d[1].v[i] - d[-1].v[i]) / 2 + (d[1 - w].v[i] - d[-1 - w].v[i] + d[1 + w].v[i] - d[w - 1].v[i]) / 4;
            float gy = (d[w].v[i] - d[-w].v[i]) / 2 + (d[w - 1].v[i] - d[-w - 1].v[i] + d[w + 1].v[i] - d[1 - w].v[i]) / 4;
            xx += gx * gx; xy += gx * gy; yy += gy * gy;
        }
        float c = yy - xx, s = -2 * xy, n = hypotf(c, s), m = sqrtf(n) / 2;       /* turned, as the edge goes across the change */
        if (m >= FAINT) r->e[y * w + x] = (Edge){ c / n, s / n, m };
    }
}

/* ---- strokes ---- */

typedef struct { float x0, y0, x1, y1, angle, length, strength; } Raw;
typedef VEC(Raw) Raws;

/* The line that goes through some of them. When they bend, they are cut where they are farthest
   from it, and each half goes on its own. It changes their order. */
static void fit(const Look *l, const Edge *e, int *list, int n, float least, int depth, Raws *out)
{
    int w = l->w;
    if ((float)n < least) return;
    double m = 0, mx = 0, my = 0, xx = 0, xy = 0, yy = 0;
    for (int i = 0; i < n; i++) { double k = e[list[i]].m; m += k; mx += k * (list[i] % w); my += k * (list[i] / w); }
    mx /= m;
    my /= m;
    for (int i = 0; i < n; i++) {
        double k = e[list[i]].m, x = list[i] % w - mx, y = list[i] / w - my;
        xx += k * x * x; xy += k * x * y; yy += k * y * y;
    }
    double a = .5 * atan2(2 * xy, xx - yy), ca = cos(a), sa = sin(a), lo = 0, hi = 0, wl = 0, wh = 0;
    for (int i = 0; i < n; i++) {
        double x = list[i] % w - mx, y = list[i] / w - my, t = x * ca + y * sa, u = y * ca - x * sa;
        lo = fmin(lo, t); hi = fmax(hi, t);
        wl = fmin(wl, u); wh = fmax(wh, u);
    }
    double length = hi - lo + 1, width = wh - wl + 1;
    if (length < least) return;
    /* how far its middle goes from the straight, in eight parts; its width says nothing of that */
    enum { PARTS = 8 };
    double sum[PARTS] = { 0 }, mass[PARTS] = { 0 }, first = 0, last = 0, far_ = 0, at = 0;
    for (int i = 0; i < n; i++) {
        double x = list[i] % w - mx, y = list[i] / w - my;
        int k = iclamp((int)((x * ca + y * sa - lo) / length * PARTS), 0, PARTS - 1);
        sum[k] += (y * ca - x * sa) * e[list[i]].m;
        mass[k] += e[list[i]].m;
    }
    for (int i = 0; i < PARTS; i++) sum[i] /= fmax(1e-9, mass[i]);
    first = sum[0];
    last = sum[PARTS - 1];
    for (int i = 1; i < PARTS - 1; i++) {
        double d = fabs(sum[i] - first - (last - first) * i / (PARTS - 1));
        if (mass[i] > 0 && d > far_) { far_ = d; at = lo + length * (i + .5) / PARTS; }
    }
    if (far_ > fmax(fmax(2, width * .35), length * .035) && length > least * 2 && depth < 6) {
        int k = 0;
        for (int i = 0; i < n; i++) {
            int p = list[i];
            if ((p % w - mx) * ca + (p / w - my) * sa < at) { list[i] = list[k]; list[k++] = p; }
        }
        fit(l, e, list, k, least, depth + 1, out);
        fit(l, e, list + k, n - k, least, depth + 1, out);
        return;
    }
    if (width > fmax(6, length * .3)) return;
    float deg = (float)(a / DEG);
    Raw o = { (float)(mx + lo * ca), (float)(my + lo * sa), (float)(mx + hi * ca), (float)(my + hi * sa),
              deg < 0 ? deg + 180 : deg, (float)length, (float)length * fmin2(1, (float)(m / n) / FULL) };
    vec_push(out, o);
}

/* From one place, all those beside it that go the same way. */
static int grow(const Look *l, const Edge *e, u8 *used, int from, int *list)
{
    int w = l->w, n = 0;
    float c = e[from].c, s = e[from].s;
    list[n++] = from;
    used[from] = 1;
    for (int i = 0; i < n; i++) for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
        int at = list[i] + dy * w + dx;         /* the outer ones are never edges */
        if (used[at] || e[at].m <= 0) continue;
        if (e[at].c * c + e[at].s * s < .7071f * hypotf(c, s)) continue;        /* 22.5 degrees */
        used[at] = 1;
        list[n++] = at;
        c += e[at].c;
        s += e[at].s;
    }
    return n;
}

static int stronger(const void *a, const void *b) { float x = ((const Raw *)a)->strength, y = ((const Raw *)b)->strength; return (x < y) - (x > y); }

static float off(const Raw *r, float x, float y)
{
    float dx = r->x1 - r->x0, dy = r->y1 - r->y0, t = fclamp(((x - r->x0) * dx + (y - r->y0) * dy) / (dx * dx + dy * dy), 0, 1);
    return hypotf(x - r->x0 - dx * t, y - r->y0 - dy * t);
}

/* What is drawn with a pen has two edges, and is one line. */
static void join(Raws *v, float gap)
{
    int n = 0;
    for (int i = 0; i < v->n; i++) {
        const Raw r = v->v[i];
        bool twin = false;
        for (int k = 0; k < n && !twin; k++)
            twin = apart(v->v[k].angle, r.angle) < 10 && off(&v->v[k], r.x0, r.y0) < gap && off(&v->v[k], r.x1, r.y1) < gap;
        if (!twin) v->v[n++] = r;
    }
    v->n = n;
}

static void find(const Look *l, Raws *out)
{
    size_t n = (size_t)l->w * (size_t)l->h;
    float diagonal = hypotf((float)l->w, (float)l->h), least = fmax2(7, diagonal * .03f);
    Dot *d = mem_alloc(n * sizeof *d);
    memcpy(d, l->dot, n * sizeof *d);
    look_blur(d, l->w, l->h, 1);
    Edge *e = mem_alloc(n * sizeof *e);
    Run r = { l, d, e };
    jobs_for(l->h, edge_row, &r);
    mem_free(d);
    /* from the clearest edges to the faintest */
    enum { LEVELS = 256 };
    int *start = mem_alloc((LEVELS + 1) * sizeof *start), *order = mem_alloc((n + 1) * sizeof *order), *list = mem_alloc((n + 1) * sizeof *list);
    u8 *used = mem_alloc(n + 1);
    #define LEVEL(i) (LEVELS - 1 - imin(LEVELS - 1, (int)(e[i].m / .5f * LEVELS)))
    for (size_t i = 0; i < n; i++) if (e[i].m > 0) start[LEVEL(i) + 1]++;
    for (int i = 0; i < LEVELS; i++) start[i + 1] += start[i];
    int all = start[LEVELS];
    for (size_t i = 0; i < n; i++) if (e[i].m > 0) order[start[LEVEL(i)]++] = (int)i;
    #undef LEVEL
    for (int i = 0; i < all; i++) if (!used[order[i]]) fit(l, e, list, grow(l, e, used, order[i], list), least, 0, out);
    mem_free(used);
    mem_free(list);
    mem_free(order);
    mem_free(start);
    mem_free(e);
    if (!out->n) return;
    qsort(out->v, (size_t)out->n, sizeof *out->v, stronger);
    join(out, fmax2(4, diagonal * .012f));
}

/* ---- where they go ---- */

static void rose(Lines *o, const Raws *v, double all)
{
    double bin[ROSE] = { 0 }, soft[ROSE], c = 0, s = 0, most = 0;
    for (int i = 0; i < v->n; i++) {
        const Raw *r = &v->v[i];
        bin[(int)(r->angle / 5) % ROSE] += r->strength;
        c += r->strength * cosf(2 * r->angle * DEG);
        s += r->strength * sinf(2 * r->angle * DEG);
    }
    o->order = hypot(c, s) / all;
    for (int i = 0; i < ROSE; i++) {
        soft[i] = bin[i] * .5 + (bin[(i + 1) % ROSE] + bin[(i + ROSE - 1) % ROSE]) * .25;
        most = fmax(most, soft[i]);
    }
    for (int i = 0; i < ROSE; i++) o->rose[i] = (float)(soft[i] / most);
    while (o->mains < COUNT(o->main)) {
        int best = 0;
        for (int i = 1; i < ROSE; i++) if (soft[i] > soft[best]) best = i;
        float mid = (float)best * 5 + 2.5f;
        double part = 0, turn = 0;
        for (int i = 0; i < v->n; i++) {
            const Raw *r = &v->v[i];
            if (apart(r->angle, mid) > 10) continue;
            part += r->strength;
            turn += r->strength * remainderf(r->angle - mid, 180);
        }
        if (part < all * .1 || soft[best] <= 0) break;
        double angle = fmod(mid + turn / part + 180, 180);
        o->main[o->mains++] = (Direction){ angle, part / all };
        for (int i = -4; i <= 4; i++) soft[(best + i + ROSE) % ROSE] = 0;
    }
}

/* ---- and whether they meet ---- */

#define AIM 2.5f                /* degrees it may be wrong by */

static bool aims(const Raw *r, float x, float y)
{
    float mx = (r->x0 + r->x1) / 2, my = (r->y0 + r->y1) / 2, dx = x - mx, dy = y - my;
    if (hypotf(dx, dy) < r->length * .6f) return false;         /* it goes through it: it does not lead there */
    float a = atan2f(dy, dx) / DEG;
    return apart(a < 0 ? a + 180 : a, r->angle) < AIM;
}

static double score(const Raws *v, int n, float x, float y, int *ways)
{
    double s = 0;
    u32 seen = 0;
    for (int i = 0; i < n; i++) if (aims(&v->v[i], x, y)) { s += v->v[i].strength; seen |= 1u << (int)(v->v[i].angle / 12) % 15; }
    for (*ways = 0; seen; seen &= seen - 1) ++*ways;
    return s;
}

static bool cross(const Raw *a, const Raw *b, float *x, float *y)
{
    float ax = a->x1 - a->x0, ay = a->y1 - a->y0, bx = b->x1 - b->x0, by = b->y1 - b->y0, d = ax * by - ay * bx;
    if (apart(a->angle, b->angle) < 5 || fabsf(d) < 1e-6f) return false;
    float t = ((b->x0 - a->x0) * by - (b->y0 - a->y0) * bx) / d;
    *x = a->x0 + ax * t;
    *y = a->y0 + ay * t;
    return true;
}

static void meeting(Lines *o, const Raws *v, double all, int w, int h)
{
    int n = imin(v->n, 160), ways;
    double best = 0;
    float bx = 0, by = 0, x, y;
    for (int i = 0; i < imin(n, 60); i++) for (int k = i + 1; k < imin(n, 60); k++) {
        if (!cross(&v->v[i], &v->v[k], &x, &y) || x < -w || y < -h || x > 2 * w || y > 2 * h) continue;
        double s = score(v, n, x, y, &ways);
        if (s > best && ways >= 3) { best = s; bx = x; by = y; }
    }
    if (best <= 0) return;
    /* the place that is nearest to all those that aim at it, a few times */
    for (int turn = 0; turn < 4; turn++) {
        double xx = 0, xy = 0, yy = 0, px = 0, py = 0;
        for (int i = 0; i < n; i++) {
            const Raw *r = &v->v[i];
            if (!aims(r, bx, by)) continue;
            double nx = -(r->y1 - r->y0) / r->length, ny = (r->x1 - r->x0) / r->length, d = nx * r->x0 + ny * r->y0;
            double k = r->strength / fmax(1, hypotf(bx - r->x0, by - r->y0));
            xx += k * nx * nx; xy += k * nx * ny; yy += k * ny * ny;
            px += k * nx * d; py += k * ny * d;
        }
        double det = xx * yy - xy * xy;
        if (fabs(det) < 1e-9) break;
        x = (float)((px * yy - py * xy) / det);
        y = (float)((py * xx - px * xy) / det);
        double s = score(v, n, x, y, &ways);
        if (s < best || ways < 3) break;
        best = s; bx = x; by = y;
    }
    int count = 0;
    for (int i = 0; i < n; i++) count += aims(&v->v[i], bx, by);
    o->part = best / all;
    if (o->part < .3 || count < 4) return;
    o->meet = true;
    o->x = bx / w;
    o->y = by / h;
}

void lines_make(Lines *o, const Look *l)
{
    Raws v = { 0 };
    double all = 0;
    memset(o, 0, sizeof *o);
    if (l->w > 8 && l->h > 8) find(l, &v);
    for (int i = 0; i < v.n; i++) all += v.v[i].strength;
    if (all > 0) {
        rose(o, &v, all);
        meeting(o, &v, all, l->w, l->h);
    }
    for (int i = 0; i < v.n; i++) {
        const Raw *r = &v.v[i];
        Stroke s = { r->x0 / (float)l->w, r->y0 / (float)l->h, r->x1 / (float)l->w, r->y1 / (float)l->h, r->angle, r->strength, FLOW_DYNAMIC, false };
        s.way = apart(r->angle, 0) <= TILT ? FLOW_CALM : apart(r->angle, 90) <= TILT ? FLOW_FIRM : FLOW_DYNAMIC;
        s.aims = o->meet && aims(r, (float)o->x * (float)l->w, (float)o->y * (float)l->h);
        o->way[s.way] += r->strength / all;
        vec_push(&o->v, s);
    }
    vec_free(&v);
}

void lines_free(Lines *o) { vec_free(&o->v); }
