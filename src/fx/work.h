/* What the files of effects share: a piece of the layer in premultiplied floats, BGRA. */
#ifndef IRO_FX_WORK_H
#define IRO_FX_WORK_H

#include "doc/effects.h"

typedef struct {
    float *px;                          /* w * h * 4 */
    int x, y, w, h;                     /* its place in the canvas */
    float *mask, *more;                 /* w * h each, for whoever needs them */
    int shape[4];                       /* where the whole layer has something */
} Piece;

/* `lanes` numbers for each place; outside of it there is nothing. */
void fx_blur(float *p, int w, int h, int lanes, float sigma);
int fx_blur_reach(float sigma);
/* What is covered, made wider by so many pixels: from `in` to `out`. */
void fx_grow(const float *in, float *out, int w, int h, float by);

void fx_shadow(Piece *p, const Fx *f);
void fx_glow(Piece *p, const Fx *f);
void fx_outline(Piece *p, const Fx *f);
void fx_color(Piece *p, const Fx *f);
void fx_levels(Piece *p, const Fx *f);

#define FX_ROWS 16
#define FX_JOBS(h) (((h) + FX_ROWS - 1) / FX_ROWS)

#endif
