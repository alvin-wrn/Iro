#include "analysis/look.h"
#include "color/space.h"
#include "doc/compose.h"
#include "jobs/jobs.h"

#define NOWHERE .6f             /* the lightness of what is empty, that is nearly not seen for being so */

static float cube(float v) { return v * v * v; }

void oklab_of(u32 rgb, float lab[3])
{
    float r = srgb_to_linear((u8)(rgb >> 16)), g = srgb_to_linear((u8)(rgb >> 8)), b = srgb_to_linear((u8)rgb);
    float l = cbrtf(.4122214708f * r + .5363325363f * g + .0514459929f * b);
    float m = cbrtf(.2119034982f * r + .6806995451f * g + .1073969566f * b);
    float s = cbrtf(.0883024619f * r + .2817188376f * g + .6299787005f * b);
    lab[0] = .2104542553f * l + .7936177850f * m - .0040720468f * s;
    lab[1] = 1.9779984951f * l - 2.4285922050f * m + .4505937099f * s;
    lab[2] = .0259040371f * l + .7827717662f * m - .8086757660f * s;
}

static bool linear_of(const float lab[3], float k, float rgb[3])
{
    float a = lab[1] * k, b = lab[2] * k;
    float l = cube(lab[0] + .3963377774f * a + .2158037573f * b);
    float m = cube(lab[0] - .1055613458f * a - .0638541728f * b);
    float s = cube(lab[0] - .0894841775f * a - 1.2914855480f * b);
    rgb[0] = 4.0767416621f * l - 3.3077115913f * m + .2309699292f * s;
    rgb[1] = -1.2684380046f * l + 2.6097574011f * m - .3413193965f * s;
    rgb[2] = -.0041960863f * l - .7034186147f * m + 1.7076147010f * s;
    for (int i = 0; i < 3; i++) if (rgb[i] < -.002f || rgb[i] > 1.002f) return false;
    return true;
}

u32 oklab_rgb(const float lab[3])
{
    float rgb[3], lo = 0, hi = 1;
    if (!linear_of(lab, 1, rgb)) {
        for (int i = 0; i < 12; i++) { float k = (lo + hi) / 2; if (linear_of(lab, k, rgb)) lo = k; else hi = k; }
        linear_of(lab, lo, rgb);
    }
    u32 out = 0xFF;
    for (int i = 0; i < 3; i++) out = out << 8 | linear_to_srgb(fclamp(rgb[i], 0, 1));
    return out;
}

float dot_far(const Dot *a, const Dot *b)
{
    float s = 0;
    for (int i = 0; i < 4; i++) s += (a->v[i] - b->v[i]) * (a->v[i] - b->v[i]);
    return sqrtf(s);
}

static void to_dots(int y, void *ctx)
{
    Look *l = ctx;
    for (int x = 0; x < l->w; x++) {
        u32 *px = &l->px[y * l->w + x], v = *px, a = v >> 24, rgb = 0;
        Dot *d = &l->dot[y * l->w + x];
        float lab[3] = { 0, 0, 0 }, k = (float)a / 255;
        if (a) {
            for (int sh = 0; sh < 24; sh += 8) rgb |= (u32)imin(255, (int)(((v >> sh & 255) * 255 + a / 2) / a)) << sh;
            oklab_of(rgb, lab);
        }
        *px = a << 24 | rgb;
        *d = (Dot){ { lab[0] * k + NOWHERE * (1 - k), lab[1] * k, lab[2] * k, k / 2 } };
    }
}

static Look *empty(int w, int h)
{
    Look *l = mem_alloc(sizeof *l);
    l->w = w;
    l->h = h;
    l->px = mem_alloc((size_t)w * (size_t)h * sizeof *l->px);
    l->dot = mem_alloc((size_t)w * (size_t)h * sizeof *l->dot);
    return l;
}

Look *look_of(const u32 *px, int w, int h)
{
    Look *l = empty(w, h);
    memcpy(l->px, px, (size_t)w * (size_t)h * sizeof *px);
    jobs_for(h, to_dots, l);
    return l;
}

Look *look_new(const Canvas *c, double aspect, ColorMode mode, Print print)
{
    double w = c->w * (aspect > 0 ? aspect : 1), h = c->h, k = fmin(1, LOOK_MOST / fmax(w, h));
    Look *l = empty(imax(1, (int)(w * k + .5)), imax(1, (int)(h * k + .5)));
    compose_preview(c, l->w, l->h, l->px, mode, print);
    jobs_for(l->h, to_dots, l);
    return l;
}

void look_free(Look *l)
{
    if (!l) return;
    mem_free(l->px);
    mem_free(l->dot);
    mem_free(l);
}

/* ---- */

typedef struct { const Dot *from; Dot *to; int n, step, lines, across, r; } Box;

static void box_line(int i, void *ctx)
{
    const Box *b = ctx;
    const Dot *s = b->from + i * b->across;
    Dot *d = b->to + i * b->across;
    double sum[4] = { 0, 0, 0, 0 };
    int n = b->n, r = b->r;
    for (int k = -r; k <= r; k++) for (int c = 0; c < 4; c++) sum[c] += s[iclamp(k, 0, n - 1) * b->step].v[c];
    for (int x = 0; x < n; x++) {
        const Dot *in_ = &s[imin(n - 1, x + r + 1) * b->step], *out = &s[imax(0, x - r) * b->step];
        for (int c = 0; c < 4; c++) { d[x * b->step].v[c] = (float)(sum[c] / (2 * r + 1)); sum[c] += in_->v[c] - out->v[c]; }
    }
}

void look_blur(Dot *d, int w, int h, int radius)
{
    if (radius < 1) return;
    Dot *t = mem_alloc((size_t)w * (size_t)h * sizeof *t);
    for (int i = 0; i < 3; i++) {
        jobs_for(h, box_line, &(Box){ d, t, w, 1, h, w, radius });
        jobs_for(w, box_line, &(Box){ t, d, h, w, w, 1, radius });
    }
    mem_free(t);
}
