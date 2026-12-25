#include "analysis/colors.h"
#include "color/space.h"
#include "jobs/jobs.h"
#include <stdlib.h>

#define STEPS 16
#define CELLS (STEPS * STEPS * STEPS)
#define SEED .09f               /* nearer than this they are shades of the same one */
#define SAME .06f
#define TWIN .12f
#define GREY .035f              /* less colour than that is none */
#define ARM (15 / 360.)         /* how far a hue may be from that of the harmony */

const char *const role_ids[ROLES] = { "neutral", "fits", "accent", "contrast", "faint", "stray", "rival" };

typedef struct { double n, pull, v[3]; int of; } Cell;
typedef struct { double n, pull, m, v[3]; float at[3]; } Group_;       /* m: of those that are really like it, that say which colour it is */

static int cell_of(u32 rgb) { return (int)((rgb >> 20 & 15) * STEPS * STEPS + (rgb >> 12 & 15) * STEPS + (rgb >> 4 & 15)); }
static float far3(const float *a, const float *b) { return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); }
static void middle(const Cell *c, float o[3]) { for (int i = 0; i < 3; i++) o[i] = (float)(c->v[i] / c->n); }

/* ---- which there are ---- */

static int gather(Cell *cell, double all, Group_ *g)
{
    int n = 0;
    float at[3];
    while (n < TONES) {
        int best = -1;
        double top = 0;
        for (int i = 0; i < CELLS; i++) {
            if (cell[i].n < all * .002) continue;
            float d = 9;
            middle(&cell[i], at);
            for (int k = 0; k < n; k++) d = fmin2(d, far3(at, g[k].at));
            if (n && d < SEED) continue;
            double score = n ? sqrt(cell[i].n) * d * d * (1 + 4 * hypotf(at[1], at[2])) : cell[i].n;
            if (score > top) { top = score; best = i; }
        }
        if (best < 0) break;
        middle(&cell[best], g[n++].at);
    }
    for (int turn = 0; turn < 8; turn++) {
        for (int k = 0; k < n; k++) { g[k].n = g[k].pull = g[k].m = 0; memset(g[k].v, 0, sizeof g[k].v); }
        for (int i = 0; i < CELLS; i++) {
            if (!cell[i].n) continue;
            middle(&cell[i], at);
            int near_ = 0;
            for (int k = 1; k < n; k++) if (far3(at, g[k].at) < far3(at, g[near_].at)) near_ = k;
            cell[i].of = near_;
            g[near_].n += cell[i].n;
            g[near_].pull += cell[i].pull;
            if (far3(at, g[near_].at) > SEED) continue;             /* half way to another one, as at the edges */
            g[near_].m += cell[i].n;
            for (int k = 0; k < 3; k++) g[near_].v[k] += cell[i].v[k];
        }
        for (int k = 0; k < n; k++) for (int i = 0; g[k].m > 0 && i < 3; i++) g[k].at[i] = (float)(g[k].v[i] / g[k].m);
    }
    return n;
}

/* Those that came to be the same are one, and what is hardly there is given to the nearest. */
static int tidy(Cell *cell, double all, Group_ *g, int n)
{
    for (;;) {
        int a = -1, b = -1;
        float least = 9;
        for (int i = 0; i < n; i++) for (int k = 0; k < n; k++) {
            if (i == k) continue;
            float d = far3(g[i].at, g[k].at);
            if ((d < SAME || g[k].n < all * .003) && d < least) { least = d; a = i; b = k; }
        }
        if (a < 0) return n;
        if (g[a].n < g[b].n) { int t = a; a = b; b = t; }
        g[a].n += g[b].n;
        g[a].pull += g[b].pull;
        if (least < SAME) {             /* the crumbs of another one do not change it */
            g[a].m += g[b].m;
            for (int i = 0; i < 3; i++) { g[a].v[i] += g[b].v[i]; g[a].at[i] = (float)(g[a].v[i] / fmax(1e-9, g[a].m)); }
        }
        for (int i = 0; i < CELLS; i++) { if (cell[i].of == b) cell[i].of = a; if (cell[i].of == n - 1) cell[i].of = b == n - 1 ? cell[i].of : b; }
        g[b] = g[--n];
        if (a == n) for (int i = 0; i < CELLS; i++) if (cell[i].of == n) cell[i].of = b;
    }
}

/* ---- the harmony ---- */

static double turns_of(double y, double x) { double a = atan2(y, x) / 6.283185307179586; return a < 0 ? a + 1 : a; }

static void hues_of(Tone *t)
{
    double rgb[3], xyz[3], lab[3];
    for (int i = 0; i < 3; i++) rgb[i] = srgb_to_linear((u8)(t->rgb >> (16 - 8 * i)));
    linear_srgb_to_xyz(rgb, xyz);
    xyz_to_lab(xyz, lab);
    float hsl[3];
    rgb_to_hsl(t->rgb, hsl, 0);
    t->hue[WHEEL_OKLAB] = turns_of(t->lab[2], t->lab[1]);
    t->hue[WHEEL_LAB] = turns_of(lab[2], lab[1]);
    t->hue[WHEEL_HSV] = hsl[0] - floorf(hsl[0]);
}

/* Its hues. Those that are neighbours are so for a quarter of the wheel, and not for all that the swatches offer. */
static int arms(Harmony h, float turn[HARMONY_MOST])
{
    int all = harmony_turns(h, turn), n = 0;
    for (int i = 0; i < all; i++) if (h != HARMONY_ANALOGOUS || fabsf(turn[i]) < .1f) turn[n++] = turn[i];
    return n;
}

/* How far out of the harmony a hue is, in turns; and the hue of the harmony it is nearest to. */
static double outside(Harmony h, double at, double hue, double *near_)
{
    float turn[HARMONY_MOST];
    int n = arms(h, turn);
    double best = 9;
    for (int i = 0; i < n; i++) {
        double d = remainder(hue - at - turn[i], 1);
        if (fabs(d) >= best) continue;
        best = fabs(d);
        if (near_) *near_ = at + turn[i];
    }
    return fmax(0, best - ARM);
}

/* From there on it is just out: one that is far does not pull the harmony away from the others. */
static double astray(Harmony h, double at, double hue, double *near_) { return fmin(30 / 360., outside(h, at, hue, near_)); }

/* How many hues of it nobody has. Two of the three of a triad are not one. The ones that touch are a single band. */
static int missing(const Colors *o, Harmony h, double at, int wheel)
{
    float turn[HARMONY_MOST];
    int n = arms(h, turn), empty = 0;
    if (h == HARMONY_ONE || h == HARMONY_ANALOGOUS) return 0;
    for (int i = 0; i < n; i++) {
        bool any = false;
        for (int k = 0; k < o->n && !any; k++)
            any = hypotf(o->tone[k].lab[1], o->tone[k].lab[2]) >= GREY && fabs(remainder(o->tone[k].hue[wheel] - at - turn[i], 1)) <= ARM + 1e-9;
        empty += !any;
    }
    return empty;
}

static double amount(const Tone *t)
{
    double c = hypotf(t->lab[1], t->lab[2]);
    return c < GREY ? 0 : sqrt(t->area) * c / (c + .05);
}

static void harmonise(Colors *o)
{
    double all = 0, top = -9;
    for (int i = 0; i < o->n; i++) all += amount(&o->tone[i]);
    o->hues = all > 0;
    o->fit = 1;
    if (!o->hues) return;
    for (int h = 0; h < HARMONIES; h++) {
        double usual = 0, covers = 0, sum = 0, lack = 0, turn[WHEELS] = { 0 };
        for (int k = 0; k < 360; k++) { double d = astray((Harmony)h, 0, k / 360., NULL); usual += d / 360; covers += d <= 0 ? 1 / 360. : 0; }
        for (int w = 0; w < WHEELS; w++) {
            double least = 9;
            for (int k = 0; k < 360; k++) {
                double cost = 0, mid = 0;
                for (int i = 0; i < o->n; i++) {
                    double m = amount(&o->tone[i]) / all;
                    if (!m) continue;
                    double near_ = 0;           /* of those that are as good, the one with them in the middle of its arms */
                    cost += m * astray((Harmony)h, k / 360., o->tone[i].hue[w], &near_);
                    mid += m * fabs(remainder(o->tone[i].hue[w] - near_, 1)) * .01;
                }
                if (cost + mid < least) { least = cost + mid; turn[w] = k / 360.; }
            }
            sum += (1 - least / usual) / WHEELS;
            lack += missing(o, (Harmony)h, turn[w], w) * .2 / WHEELS;
        }
        if (sum - covers * .25 - lack > top + 1e-6) {
            top = sum - covers * .25 - lack;
            o->harmony = (Harmony)h;
            o->fit = fclamp((float)sum, 0, 1);
            memcpy(o->turn, turn, sizeof turn);
        }
    }
}

/* ---- what each one does ---- */

static double part_of(const Colors *o, double *all)
{
    double in_ = 0;
    *all = 0;
    for (int i = 0; i < o->n; i++) { double m = amount(&o->tone[i]); *all += m; if (o->tone[i].fits >= 2) in_ += m; }
    return in_;
}

static u32 nearest(const Colors *o, const Tone *t)
{
    double near_ = 0;
    if (outside(o->harmony, o->turn[WHEEL_OKLAB], t->hue[WHEEL_OKLAB], &near_) <= 0) return t->rgb;
    double d = remainder(t->hue[WHEEL_OKLAB] - near_, 1), h = (near_ + copysign(ARM * .6, d)) * 6.283185307179586, c = hypotf(t->lab[1], t->lab[2]);
    const float lab[3] = { t->lab[0], (float)(c * cos(h)), (float)(c * sin(h)) };
    return oklab_rgb(lab);
}

static void roles(Colors *o)
{
    int main_ = -1;
    for (int i = 0; i < o->n; i++) {
        Tone *t = &o->tone[i];
        for (int w = 0; amount(t) > 0 && w < WHEELS; w++) t->fits += outside(o->harmony, o->turn[w], t->hue[w], NULL) <= 1e-9;
        if (amount(t) > 0 && t->fits >= 2 && (main_ < 0 || amount(t) > amount(&o->tone[main_]))) main_ = i;
    }
    for (int i = 0; i < o->n; i++) {
        Tone *t = &o->tone[i];
        double ratio = t->pull / fmax(1e-9, t->area);
        t->twin = -1;
        t->better = t->rgb;
        for (int k = 0; k < i && t->twin < 0; k++) if (far3(t->lab, o->tone[k].lab) < TWIN && fabsf(t->lab[0] - o->tone[k].lab[0]) < .08f) t->twin = k;
        if (amount(t) <= 0) { t->role = ROLE_NEUTRAL; continue; }
        if (t->fits >= 2) { t->role = t->area < .1 && ratio > 2 ? ROLE_ACCENT : ROLE_FITS; continue; }
        int opposite = 0;
        for (int w = 0; main_ >= 0 && w < WHEELS; w++) opposite += fabs(remainder(t->hue[w] - o->tone[main_].hue[w], 1)) > 100 / 360.;
        t->better = nearest(o, t);
        t->role = t->area >= .12 ? ROLE_RIVAL : t->area < .05 && opposite >= 2 && ratio > 1.5 ? ROLE_CONTRAST : t->pull < .03 ? ROLE_FAINT : ROLE_STRAY;
    }
    double all, in_ = part_of(o, &all);
    o->inside = all > 0 ? in_ / all : 1;
}

/* Where two colours meet there is a third one that nobody put there: it is of one of those beside it. */
static void clean(const Look *l, Colors *o)
{
    size_t n = (size_t)l->w * (size_t)l->h;
    u8 *loose = mem_alloc(n + 1);
    for (size_t i = 0; i < n; i++) loose[i] = o->of[i] < TONES && far3(l->dot[i].v, o->tone[o->of[i]].lab) > .1f;
    for (int y = 1; y < l->h - 1; y++) for (int x = 1; x < l->w - 1; x++) {
        int at = y * l->w + x;
        float least = 9;
        if (!loose[at]) continue;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
            int k = at + dy * l->w + dx;
            if (loose[k] || o->of[k] >= TONES) continue;
            float d = far3(l->dot[at].v, o->tone[o->of[k]].lab);
            if (d < least) { least = d; o->of[at] = o->of[k]; }
        }
    }
    mem_free(loose);
}

/* ---- */

static int bigger(const void *a, const void *b) { double x = ((const Tone *)a)->area, y = ((const Tone *)b)->area; return (x < y) - (x > y); }

void colors_make(Colors *o, const Look *l, const Weight *w)
{
    size_t n = (size_t)l->w * (size_t)l->h;
    Cell *cell = mem_alloc(CELLS * sizeof *cell);
    Group_ g[TONES] = { 0 };
    double all = 0, pull = 0, light[256] = { 0 }, warm = 0, colour = 0;
    memset(o, 0, sizeof *o);
    o->w = l->w;
    o->h = l->h;
    o->of = mem_alloc(n + 1);
    for (size_t i = 0; i < n; i++) {
        u32 px = l->px[i], a = px >> 24;
        float lab[3];
        if (a < 8) continue;
        double m = a / 255., p = w->map[i];
        if (a == 255) memcpy(lab, l->dot[i].v, sizeof lab); else oklab_of(px, lab);
        Cell *c = &cell[cell_of(px)];
        c->n += m;
        c->pull += p;
        for (int k = 0; k < 3; k++) c->v[k] += lab[k] * m;
        all += m;
        pull += p;
        light[iclamp((int)(lab[0] * 255), 0, 255)] += m;
        double chroma = hypotf(lab[1], lab[2]);
        if (chroma >= GREY) { colour += chroma * m; if (lab[1] * .643f + lab[2] * .766f > 0) warm += chroma * m; }
    }
    if (all > 0) {
        o->n = tidy(cell, all, g, gather(cell, all, g));
        double sum = 0;
        int k = 0;
        while (k < 255 && (sum += light[k]) < all * .005) k++;
        o->dark = k / 255.;
        for (k = 255, sum = 0; k > 0 && (sum += light[k]) < all * .02;) k--;
        o->light = k / 255.;
        o->warm = colour > 0 ? warm / colour : 0;
    }
    int place[TONES];
    for (int i = 0; i < o->n; i++) {
        Tone *t = &o->tone[i];
        memcpy(t->lab, g[i].at, sizeof t->lab);
        t->rgb = oklab_rgb(t->lab);
        t->area = g[i].n / all;
        t->pull = pull > 0 ? g[i].pull / pull : t->area;
        t->twin = i;                    /* its number, until they are in order */
        hues_of(t);
    }
    if (o->n) qsort(o->tone, (size_t)o->n, sizeof *o->tone, bigger);
    for (int i = 0; i < o->n; i++) place[o->tone[i].twin] = i;
    for (size_t i = 0; i < n; i++) o->of[i] = l->px[i] >> 24 < 8 ? TONES : (u8)place[cell[cell_of(l->px[i])].of];
    mem_free(cell);
    clean(l, o);
    harmonise(o);
    roles(o);
}

void colors_free(Colors *o) { mem_free(o->of); o->of = NULL; }
