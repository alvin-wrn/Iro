/* Lines inside of an outline, and lines as big as there is room for. For the second, words are
   shared out among as many lines as leave the least room empty; each line is measured by its ink. */
#include "media/typeset.h"

#define ROWS 512                /* in which an outline is looked at */
#define LEVELS 10               /* 2 to that, at least ROWS */
#define GAP .1                  /* between two lines, of what one is high, when nobody says it */
#define AROUND 3                /* how many lines more and less than what seems right are tried */

/* For each row, the widest stretch that is inside; and what all those of 2, 4, 8... rows have in common. */
typedef struct { double top, bottom, left, right; int widest; double *l[LEVELS], *r[LEVELS]; } Region;

typedef struct { Cut c; bool empty; double x, w, up, down, y, h, l, r, k; } Row;      /* x, w, up, down: its ink */
typedef VEC(Row) Rows;

static int by_x(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

static void region_free(Region *g) { mem_free(g->l[0]); g->l[0] = NULL; }

static bool region_of(Region *g, const Setting *s)
{
    Path p = { 0 };
    const Typeset *t = s->t;
    const bool turned = t->columns && s->o->rightward;
    memset(g, 0, sizeof *g);
    path_reset(&p, .1f);
    form_outline(s->o->rail, &p);
    double (*v)[2] = mem_alloc((size_t)(p.pt.n + 1) * sizeof *v);
    double b[4] = { 1e300, 1e300, -1e300, -1e300 };
    for (int i = 0; i < p.pt.n; i++) {
        typeset_from(t, p.pt.v[i].x, p.pt.v[i].y, &v[i][0], &v[i][1]);
        for (int c = 0; c < 2; c++) { b[c] = fmin(b[c], v[i][c]); b[c + 2] = fmax(b[c + 2], v[i][c]); }
    }
    for (int i = 0; i < p.pt.n && turned; i++) v[i][1] = b[1] + b[3] - v[i][1];
    bool some = p.pt.n > 2 && b[2] - b[0] > 1e-3 && b[3] - b[1] > 1e-3;
    g->left = b[0]; g->right = b[2]; g->top = b[1]; g->bottom = b[3];
    if (some) {
        double *all = mem_alloc((size_t)LEVELS * ROWS * 2 * sizeof *all), high = (g->bottom - g->top) / ROWS, most = 0;
        for (int i = 0; i < LEVELS; i++) { g->l[i] = all + i * ROWS; g->r[i] = all + (LEVELS + i) * ROWS; }
        VEC(double) x = { 0 };
        for (int k = 0; k < ROWS; k++) {
            double y = g->top + (k + .5) * high;
            x.n = 0;
            for (int q = 0; q < p.sub.n; q++) for (int i = 0, n = p.sub.v[q].n; i < n; i++) {
                const double *a = v[p.sub.v[q].first + i], *c = v[p.sub.v[q].first + (i + 1) % n];
                if ((a[1] <= y) != (c[1] <= y)) vec_push(&x, a[0] + (c[0] - a[0]) * (y - a[1]) / (c[1] - a[1]));
            }
            if (x.n) qsort(x.v, (size_t)x.n, sizeof *x.v, by_x);
            g->l[0][k] = 1e300;
            g->r[0][k] = -1e300;
            for (int i = 0; i + 1 < x.n; i += 2) if (x.v[i + 1] - x.v[i] > fmax(0, g->r[0][k] - g->l[0][k])) { g->l[0][k] = x.v[i]; g->r[0][k] = x.v[i + 1]; }
            if (g->r[0][k] - g->l[0][k] > most) { most = g->r[0][k] - g->l[0][k]; g->widest = k; }
        }
        vec_free(&x);
        for (int i = 1; i < LEVELS; i++) for (int k = 0; k + (1 << i) <= ROWS; k++) {
            g->l[i][k] = fmax(g->l[i - 1][k], g->l[i - 1][k + (1 << (i - 1))]);
            g->r[i][k] = fmin(g->r[i - 1][k], g->r[i - 1][k + (1 << (i - 1))]);
        }
        some = most > 0;
    }
    mem_free(v);
    path_free(&p);
    if (!some) region_free(g);
    return some;
}

/* What is free all along that band: how wide it is, and from where to where. */
static double room(const Region *g, double y0, double y1, double *l, double *r)
{
    *l = g->left;
    *r = g->right;
    if (!g->l[0]) return *r - *l;
    double high = (g->bottom - g->top) / ROWS;
    int a = (int)floor((y0 - g->top) / high + 1e-6), b = (int)ceil((y1 - g->top) / high - 1e-6) - 1, i = 0;
    b = imax(a, b);
    if (a < 0 || b >= ROWS) return 0;
    while (2 << i <= b - a + 1) i++;
    *l = fmax(g->l[i][a], g->l[i][b + 1 - (1 << i)]);
    *r = fmin(g->r[i][a], g->r[i][b + 1 - (1 << i)]);
    return fmax(0, *r - *l);
}

static double side(const Setting *s) { return s->o->align == TEXT_LEFT ? 0 : s->o->align == TEXT_CENTER ? .5 : 1; }

/* ---- of the size they are ---- */

typedef struct { double first, last; bool fits; } Went;

static Went lines(Setting *s, const Region *g, double y, double step, bool put)
{
    double high = s->t->up + s->t->down;
    Went w = { .first = 1e300, .last = y, .fits = true };
    for (int a = 0, b = 0; a <= s->n; a = b + s->v[b].hard) {
        double l, r, at = y, is = 0;
        b = a;
        bool broken = true;
        for (; at + high <= g->bottom + 1e-6; at += step / 8) {
            is = room(g, at, at + high, &l, &r);
            b = setting_cut(s, a, is, &broken);
            if (is > high * .3 && !broken && (b == a || setting_x(s, a, a) + s->v[a].wide <= is)) break;
            broken = true;
        }
        if (broken) {                   /* it goes out, but it is not lost */
            w.fits = false;
            at = y;
            l = g->l[0][g->widest];
            r = g->r[0][g->widest];
            is = r - l;
            b = setting_cut(s, a, is, &broken);
        }
        double ink = 0;
        for (int i = a; i < b; i++) if (!s->v[i].blank) ink = setting_x(s, a, i) + s->v[i].wide;
        if (put) setting_put(s, (Cut){ a, b }, l + (is - ink) * side(s), at + s->t->up, 1);
        w.first = fmin(w.first, at);
        w.last = at + high;
        y = at + step;
    }
    return w;
}

static void inside(Setting *s, const Region *g)
{
    double start = g->top, step = s->step, deep = g->bottom - g->top, cell = deep / 48;
    TextStand how = s->o->stand;
    Went w = lines(s, g, start, step, false);
    if (w.fits && how == TEXT_SPREAD) {
        double a = 1, b = 1 + deep / step;
        for (int i = 0; i < 16; i++) { double m = (a + b) / 2; if (lines(s, g, start, step * m, false).fits) a = m; else b = m; }
        step *= a;
    } else if (w.fits && how != TEXT_TOP) {
        double a = start, b = start;    /* the last one that is right, and the next */
        for (int i = 1; i < 48; i++) {
            double at = g->top + i * cell;
            w = lines(s, g, at, step, false);
            b = at;
            if (!w.fits || (how == TEXT_MIDDLE && w.first - g->top > g->bottom - w.last)) break;
            a = at;
        }
        for (int i = 0; i < 12; i++) {
            double m = (a + b) / 2;
            w = lines(s, g, m, step, false);
            if (w.fits && !(how == TEXT_MIDDLE && w.first - g->top > g->bottom - w.last)) a = m; else b = m;
        }
        start = a;
    }
    lines(s, g, start, step, true);
}

/* ---- as big as there is room ---- */

static Row row_of(const Setting *s, Cut c)
{
    Row r = { .c = c, .empty = true, .x = 1e300, .up = -1e300, .down = -1e300 };
    double end = -1e300;
    for (int i = c.a; i < c.b; i++) {
        const Item *v = &s->v[i];
        if (v->blank || !(v->ink[2] > v->ink[0])) continue;
        double x = setting_x(s, c.a, i);
        r.empty = false;
        r.x = fmin(r.x, x + v->ink[0]);
        end = fmax(end, x + v->ink[2]);
        r.up = fmax(r.up, -v->ink[1]);
        r.down = fmax(r.down, v->ink[3]);
    }
    r.w = r.empty ? 0 : end - r.x;
    if (r.empty) r.x = r.up = r.down = 0;
    return r;
}

/* Among that many lines at most, none much longer than another for the room it has. False: it cannot be. */
static bool shared(const Setting *s, const double *part, int n, double longest, Rows *out)
{
    out->n = 0;
    for (int a = 0, b; a <= s->n; a = b + s->v[b].hard) {
        bool broken;
        if (out->n == n) return false;
        b = setting_cut(s, a, longest * part[out->n], &broken);
        double wide = 0;
        for (int i = a; i < b && !broken; i++) if (!s->v[i].blank) wide = setting_x(s, a, i) + s->v[i].wide;
        if (broken || (b > a && wide > longest * part[out->n] + 1e-6)) return false;     /* words stay whole */
        vec_push(out, ((Row){ .c = { a, b } }));
    }
    return true;
}

static bool share(const Setting *s, const Region *g, bool ends, int n, Rows *out)
{
    double *part = mem_alloc((size_t)n * sizeof *part), most = 0, all = s->v[s->n].start + s->size, lo = 0, hi, l, r;
    for (int i = 0; i < n; i++) {
        double each = (g->bottom - g->top) / n, y = g->top + (i + .5) * each;
        part[i] = ends ? room(g, y - each * .25, y + each * .25, &l, &r) : 1;
        most = fmax(most, part[i]);
    }
    for (int i = 0; i < n; i++) part[i] = most > 0 ? fmax(.15, part[i] / most) : 1;
    hi = all / .15;
    if (!shared(s, part, n, hi, out)) { mem_free(part); return false; }
    for (int i = 0; i < 26; i++) { double m = (lo + hi) / 2; if (shared(s, part, n, m, out)) hi = m; else lo = m; }
    shared(s, part, n, hi, out);
    mem_free(part);
    for (int i = 0; i < out->n; i++) out->v[i] = row_of(s, out->v[i].c);
    return true;
}

/* In a box. What they fill, of all of it. */
static double boxed(Rows *v, const Region *g, bool ends, double gap, TextStand how)
{
    double wide = g->right - g->left, sum = 0, area = 0, each, f = 1;
    int full = 0;
    for (int i = 0; i < v->n; i++) if (!v->v[i].empty) { sum += (v->v[i].up + v->v[i].down) * wide / v->v[i].w; full++; }
    if (!full) return 0;
    each = sum / full;
    double all = sum + (v->n - full) * each / 2 + (v->n - 1) * gap * each, left = 0, more = 0;
    if (ends && all > g->bottom - g->top) f = (g->bottom - g->top) / all;
    else if (ends) left = g->bottom - g->top - all;
    if (how == TEXT_SPREAD && v->n > 1) more = left / (v->n - 1);
    double y = g->top + (how == TEXT_MIDDLE ? left / 2 : how == TEXT_BOTTOM ? left : 0);
    for (int i = 0; i < v->n; i++) {
        Row *r = &v->v[i];
        r->l = g->left;
        r->r = g->right;
        r->y = y;
        r->k = f * (r->empty ? each / 2 : wide / r->w);
        r->h = r->empty ? f * each / 2 : r->k * (r->up + r->down);
        area += r->empty ? 0 : r->h * r->k * r->w;
        y += r->h + gap * each * f + more;
    }
    return area;
}

/* In an outline, from there downwards and using that part of the width. squeezed: the last ones had no room left. */
static double shaped(Rows *v, const Region *g, double y, double f, double gap, bool *squeezed)
{
    double each = (g->bottom - g->top) / v->n, area = 0;
    *squeezed = false;
    for (int i = 0; i < v->n; i++) {
        Row *r = &v->v[i];
        r->y = y;
        if (r->empty) { r->h = each / 2; room(g, y, y + r->h, &r->l, &r->r); y += r->h + gap * each; continue; }
        double ratio = (r->up + r->down) / r->w, lo = 0, hi = ratio * f * room(g, y, y, &r->l, &r->r);
        for (int q = 0; q < 14; q++) { double m = (lo + hi) / 2; if (ratio * f * room(g, y, y + m, &r->l, &r->r) >= m) lo = m; else hi = m; }
        r->h = lo;
        double is = room(g, y, y + lo, &r->l, &r->r);
        r->k = lo / (r->up + r->down);
        *squeezed |= lo <= 0 || r->k * r->w < .97 * f * is;
        area += lo * r->k * r->w;
        y += lo + gap * each;
    }
    return area;
}

/* What they fill, less when one of them is lost beside the others. */
static double worth(Rows *v, const Region *g, double y, double f, double gap, bool *bad, double *area)
{
    double a = shaped(v, g, y, f, gap, bad), least = 1e300, sum = 0;
    int n = 0;
    for (int i = 0; i < v->n; i++) if (!v->v[i].empty) { least = fmin(least, v->v[i].k); sum += v->v[i].k; n++; }
    *area = a;
    return n && sum > 0 ? a * fmin(1, least * n / sum / .6) : 0;
}

static double widest_of(Rows *v, const Region *g, double y, double gap, double least, double *f)
{
    bool bad;
    double lo = 0, hi = 1, area, best = worth(v, g, y, *f = 1, gap, &bad, &area);
    if (!bad) hi = 0; else best = 0;
    for (int i = 0; i < 7 && hi > 0; i++) { double m = (lo + hi) / 2; shaped(v, g, y, m, gap, &bad); if (bad) hi = m; else lo = m; }
    if (lo > 0) best = worth(v, g, y, *f = lo, gap, &bad, &area);
    /* a little narrower there may be a better place for the last ones, if any is lost */
    for (double top = *f, k = .94, all = area; k > .7 && best < all && all * k > fmax(best, least); k -= .08) { double a = worth(v, g, y, top * k, gap, &bad, &area); if (!bad && a > best) { best = a; *f = top * k; } }
    return best;
}

static double outlined(Rows *v, const Region *g, double gap)
{
    double best = 0, at = g->top, with = 1, f, a, cell = (g->bottom - g->top) / 20;
    bool any;
    #define TRY(y) if ((a = widest_of(v, g, y, gap, best, &f)) > best) { best = a; at = y; with = f; }
    for (int i = 0; i < 20; i++) TRY(g->top + i * cell)
    const double from = at;
    for (int i = -4; i <= 4; i++) if (i) TRY(fmax(g->top, from + i * cell / 5))
    #undef TRY
    shaped(v, g, at, with, gap, &any);
    return best;
}

static bool filled(Setting *s, const Region *g, bool ends)
{
    double gap = s->o->leading > 0 ? fmin(3, fmax(-.5, s->o->leading - 1)) : GAP, ink = 0, high = 0, best = 0;
    int hard = 0, most = 0, some = 0;
    for (int i = 0; i <= s->n; i++) {
        const Item *v = &s->v[i];
        hard += v->hard;
        most += v->hard || v->may;
        if (!v->blank) { ink += v->wide; high += v->ink[3] - v->ink[1]; some++; }
    }
    if (!some) return false;
    /* as many lines as would fill it if all were as high as letters are */
    int n = hard;
    if (ends) {
        double area = 0, l, r, each = (g->bottom - g->top) / 32;
        for (int i = 0; i < 32; i++) area += room(g, g->top + (i + .3) * each, g->top + (i + .7) * each, &l, &r) * each;
        double line = high / some * 1.2 * (1 + gap), wide = area / (g->bottom - g->top);
        if (line > 0 && wide > 0) n = (int)fmin(most, sqrt((g->bottom - g->top) * ink / (wide * line)) + .5);
    }
    Rows now = { 0 }, chosen = { 0 };
    for (int i = -AROUND - 1; i <= AROUND; i++) {
        int k = i < -AROUND ? hard : n + i;
        if (k < hard || (k == hard && i >= -AROUND) || k > most || (!ends && i >= -AROUND) || !share(s, g, ends, k, &now)) continue;
        double a = g->l[0] ? outlined(&now, g, gap) : boxed(&now, g, ends, gap, s->o->stand);
        if (a <= best) continue;
        best = a;
        Rows was = chosen;
        chosen = now;
        now = was;
    }
    for (int i = 0; i < chosen.n; i++) {
        const Row *r = &chosen.v[i];
        if (r->empty) setting_put(s, r->c, r->r > r->l ? r->l + (r->r - r->l) * side(s) : (g->left + g->right) / 2, r->y + r->h * .8, r->h / (s->t->up + s->t->down));
        else setting_put(s, r->c, r->l + (r->r - r->l - r->k * r->w) * side(s) - r->k * r->x, r->y + r->k * r->up, r->k);
    }
    vec_free(&now);
    vec_free(&chosen);
    return best > 0;
}

bool setting_fill(Setting *s)
{
    Region g = { .right = s->measure, .top = s->top, .bottom = s->top + s->depth };
    if (s->o->place == TEXT_INSIDE && s->o->rail) {
        if (!region_of(&g, s)) return false;
        s->left = g.left;
        s->measure = g.right - g.left;
        s->top = g.top;
        s->depth = g.bottom - g.top;
        if (!s->o->fill || !filled(s, &g, true)) inside(s, &g);
        region_free(&g);
        return true;
    }
    if (!s->o->fill || !(s->measure > 0)) return false;
    if (!(s->depth > 0)) g.top = -s->t->up;
    return filled(s, &g, s->depth > 0);
}
