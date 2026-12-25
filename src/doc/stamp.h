/* The shape of a brush made ready to be painted many times: drawn once as large as it
   will be, and smaller and smaller for when it has to be less. */
#ifndef IRO_DOC_STAMP_H
#define IRO_DOC_STAMP_H

#include "doc/nib.h"
#include "doc/paint.h"

#define STAMP_LEVELS 13

typedef struct {
    Nib *of;                            /* NULL: nothing yet */
    float r, edge;                      /* made for that radius; it goes from -edge to edge radii */
    int levels, n[STAMP_LEVELS];
    u16 *v[STAMP_LEVELS];
} Stamp;

void stamp_make(Stamp *s, Nib *of, float r);        /* does nothing if it is so already */
void stamp_free(Stamp *s);
float stamp_at(const Stamp *s, float x, float y);   /* how much it paints there, of 1, in radii from its centre */

/* One time that it is painted. */
typedef struct {
    float x, y, alpha;
    float hx, hy;                       /* half of the box it is in */
    float back[4];                      /* from pixels to radii */
    int level;
} Imprint;

/* m: from radii to pixels. False when there is nothing to paint. */
bool stamp_print(const Stamp *s, const float m[4], float x, float y, float alpha, Imprint *out);
/* n pixels from x0 on, in the row y, over what they had: 65535 is covered. */
void stamp_row(const Stamp *s, const Imprint *p, int x0, int y, int n, u16 *row);

/* A whole stroke through those points, on the thread that calls and over w by h: for a preview. */
void stamp_stroke(Stamp *s, const Brush *b, const float (*pt)[2], int points, u16 *out, int w, int h);

#endif
