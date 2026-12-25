#include "color/palette.h"

#define STEPS 16
#define CELLS (STEPS * STEPS * STEPS)

typedef struct { double n, r, g, b; } Cell;
struct Palette { Cell cell[CELLS]; };

Palette *palette_new(void) { return mem_alloc(sizeof(Palette)); }

void palette_add(Palette *p, u32 px)
{
    u32 a = px >> 24;
    if (a < 8) return;
    double k = 255. / a, r = fmin(255, (px >> 16 & 255) * k), g = fmin(255, (px >> 8 & 255) * k), b = fmin(255, (px & 255) * k), w = a / 255.;
    Cell *c = &p->cell[((int)r >> 4) * STEPS * STEPS + ((int)g >> 4) * STEPS + ((int)b >> 4)];
    c->n += w;
    c->r += r * w;
    c->g += g * w;
    c->b += b * w;
}

/* How much there is in a cell and in those beside it, that are the same colour cut in two. */
static Cell around(const Palette *p, int r, int g, int b)
{
    Cell o = { 0, 0, 0, 0 };
    for (int i = imax(0, r - 1); i <= imin(STEPS - 1, r + 1); i++)
        for (int j = imax(0, g - 1); j <= imin(STEPS - 1, g + 1); j++)
            for (int k = imax(0, b - 1); k <= imin(STEPS - 1, b + 1); k++) {
                const Cell *c = &p->cell[i * STEPS * STEPS + j * STEPS + k];
                o.n += c->n; o.r += c->r; o.g += c->g; o.b += c->b;
            }
    return o;
}

int palette_take(Palette *p, u32 *out, int most)
{
    int n = 0;
    double all = 0;
    for (int i = 0; i < CELLS; i++) all += p->cell[i].n;
    while (n < most) {
        Cell best = { 0, 0, 0, 0 };
        int at = -1;
        double top = 0;
        for (int i = 0; i < CELLS; i++) {
            if (!p->cell[i].n) continue;
            Cell c = around(p, i / (STEPS * STEPS), i / STEPS % STEPS, i % STEPS);
            double r = c.r / c.n, g = c.g / c.n, b = c.b / c.n;
            /* what has colour says more of a picture than its greys */
            double score = c.n * (1 + (fmax(r, fmax(g, b)) - fmin(r, fmin(g, b))) / 128);
            if (score > top) { top = score; best = c; at = i; }
        }
        if (at < 0 || (n && best.n < all / 200)) break;
        u32 r = (u32)(best.r / best.n + .5), g = (u32)(best.g / best.n + .5), b = (u32)(best.b / best.n + .5);
        out[n++] = r << 16 | g << 8 | b;
        /* and nothing that looks like it */
        for (int i = 0; i < CELLS; i++) {
            Cell *c = &p->cell[i];
            if (!c->n) continue;
            double x = c->r / c->n - r, y = c->g / c->n - g, z = c->b / c->n - b;
            if (x * x + y * y + z * z < 48 * 48) c->n = c->r = c->g = c->b = 0;
        }
    }
    return n;
}

void palette_free(Palette *p) { mem_free(p); }
