/* What the files of effects share: a piece of the layer in premultiplied floats, BGRA. */
#ifndef IRO_FX_WORK_H
#define IRO_FX_WORK_H

#include "doc/document.h"

/* The pieces of a layer that touch no other: letters, strokes. */
typedef struct {
    int x, y, w, h, n;
    int *label;                         /* w * h: which one, from 1; 0, none */
    float (*box)[4];                    /* of each one, from 0: its middle and half its size */
} Islands;

typedef struct {
    float *px;                          /* w * h * 4 */
    int x, y, w, h;                     /* its place in the canvas */
    int shape[4];                       /* where the whole layer has something */
    double page[4];                     /* the canvas */
    const Islands *islands;             /* NULL when nobody needs them */
} Piece;

/* `lanes` numbers for each place; outside of it there is nothing. */
void fx_blur(float *p, int w, int h, int lanes, float sigma);
int fx_blur_reach(float sigma);
/* From each pixel to the end of the closest one with that much or more: less than nothing
   inside, very far when there is none. `at`, if given: which one it is, or -1. */
bool fx_far(const float *in_, float level, float *out, int *at, int w, int h);

/* What is covered, made wider by so many pixels: from `in` to `out`. */
void fx_grow(const float *in, float *out, int w, int h, float by);

Islands *islands_new(const Store *s, const int shape[4]);       /* NULL when there is no memory */
void islands_free(Islands *s);

/* Under what there is, or over it and without going out of it when it is of the inside. With
   `apart` it is left there, as big as the piece, instead of under it. */
bool fx_halo(Piece *p, const Fx *f, float *apart);
int fx_halo_reach(const Fx *f);
bool fx_halo_even(const Fx *f);         /* does it look the same to every side? */
void fx_color(Piece *p, const Fx *f);
void fx_levels(Piece *p, const Fx *f);
void fx_fill(Piece *p, const Fx *f);

#define FX_ROWS 16
#define FX_JOBS(h) (((h) + FX_ROWS - 1) / FX_ROWS)

#endif
