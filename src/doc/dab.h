/* A stroke is a line of dabs. Here is where each one falls and what it covers, the same when it
   is painted and when it is drawn again at another size. */
#ifndef IRO_DOC_DAB_H
#define IRO_DOC_DAB_H

#include "doc/paint.h"
#include "doc/stamp.h"
#include "doc/transform.h"

/* ---- along the way ---- */

typedef struct { bool has; float x, y, p, rest; double gone; } Walk;    /* rest: how much of the way to the next dab is done, of 1 */
typedef void (*WalkDab)(void *ctx, float x, float y, float r, float alpha, double way);
/* From where it was to there; the first time, one dab there. */
void walk_to(Walk *w, const Brush *b, float x, float y, float pressure, WalkDab put, void *ctx);

/* ---- one of them ---- */

typedef struct {
    float x, y, r, alpha;               /* r: as far as it reaches, about */
    bool even;                          /* a round one is still round there */
    float back[4];                      /* and if not, from pixels to its radius */
    Imprint print;                      /* when it has a shape of its own */
} Dab;

/* Seen through m, that has no perspective. s: the shape of the brush, when it has one. False: it paints nothing. */
bool dab_place(const Brush *b, const Stamp *s, const double m[static 9], float x, float y, float r, float alpha, double way, Dab *out);
/* Over what a tile has covered already; ox, oy: its corner. box grows with what it touches, in the tile. tip: tip_table, with the last one twice. */
void dab_cover(const Brush *b, const Stamp *s, const float *tip, const Dab *d, int ox, int oy, u16 *cover, int box[4]);

/* ---- and its colour, k of 65535 ---- */

static inline u32 mix_pixel(u32 base, u32 color, u32 k, bool erase)
{
    u32 inv = 65535 - k, out = 0;
    for (int sh = 0; sh < 32; sh += 8) {
        u32 v = (base >> sh & 255) * inv + (erase ? 0 : (color >> sh & 255) * k);
        out |= (v + 32767) / 65535 << sh;
    }
    return out;
}

/* The colour as opaque as what is there. */
static inline u32 mix_inside(u32 base, u32 color, u32 k)
{
    u32 a = base >> 24, c = a << 24;
    for (int sh = 0; sh < 24; sh += 8) c |= ((color >> sh & 255) * a + 127) / 255 << sh;
    return a << 24 | (mix_pixel(base, c, k, false) & 0xFFFFFF);
}

#endif
