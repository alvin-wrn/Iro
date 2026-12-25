/* The shape of a brush: a matrix of points, each one with how much it paints.

   The points say with how much detail it is drawn, and never how large it is: what
   is painted is one smooth blot that goes through them, at any size. There may be
   several pieces apart from each other. Its centre is that of the space taken by
   the points that paint, and its reach goes from there to the farthest place of the blot.

   Whoever has only one reference may write on it, and calls nib_settle after it. */
#ifndef IRO_DOC_NIB_H
#define IRO_DOC_NIB_H

#include "core/base.h"
#include "platform/win.h"

#define NIB_MOST 256                    /* on each side */

typedef struct {
    volatile LONG refs;
    int w, h;
    float cx, cy, reach;                /* in points from the corner; 0 when nothing paints */
    u8 at[];                            /* by rows */
} Nib;

Nib *nib_new(int w, int h);             /* it paints nothing */
Nib *nib_ref(Nib *n);
void nib_free(Nib *n);
Nib *nib_own(Nib **n);                  /* one that nobody else has, in the same place */
void nib_settle(Nib *n);                /* finds its centre and its reach */
bool nib_same(const Nib *a, const Nib *b);
Nib *nib_resize(const Nib *n, int w, int h);        /* the same drawing with more or fewer points */

/* Those that are made at once: first the ones of tip.h. */
typedef enum { NIB_SQUARE = 6, NIB_DIAMOND, NIB_TRIANGLE, NIB_STAR, NIB_FLAT, NIB_SPRAY, NIB_SHAPES } NibShape;
const char *nib_shape_id(int s);        /* also "tip.<id>" in the texts */
Nib *nib_shape(int s, int w, int h);

/* With the mouse: from one point to another, both of them in it. */
typedef enum { NIB_LINE, NIB_BOX, NIB_OVAL, NIB_FILL } NibFigure;
enum { NIB_SIDES = 1, NIB_ENDS = 2 };   /* what is drawn is also on the other side */
void nib_draw(Nib *n, NibFigure f, int x0, int y0, int x1, int y1, u8 v, bool full, int mirror);
void nib_invert(Nib *n);
Nib *nib_turn(const Nib *n);            /* a quarter to the right */

/* The blot at a place, in points: how far inside of it (its edge is at NIB_EDGE), which
   way that grows, and how much it paints there. */
#define NIB_EDGE .47f                   /* a little less than half: points that touch by a corner are together */
float nib_field(const Nib *n, float x, float y, float grow[2], float *paints);
/* Its edge, as pieces of line x0 y0 x1 y1 in reaches from the centre. How many there
   are; only those that fit are written. */
int nib_outline(const Nib *n, float (*to)[4], int cap);

#endif
