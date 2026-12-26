/* What was painted on a layer, remembered as it was painted: from it the same can be drawn again
   at any size. Each one says what there was before it, so that those of different moments share
   nearly everything, and undoing is going back to the one before. Nobody changes one.

   It is in the pixels it tells about (Store.ink). What changes them in another way leaves them
   without it, and then the next stroke begins from the pixels there are. */
#ifndef IRO_DOC_INK_H
#define IRO_DOC_INK_H

#include "doc/paint.h"
#include "doc/stamp.h"
#include "doc/transform.h"

typedef struct { volatile LONG refs; Sway v[SWAYS]; } Swaying;
typedef enum { INK_BASE, INK_MOVE, INK_STROKE } InkKind;
typedef struct InkLog {
    volatile LONG refs;
    InkKind kind;
    struct InkLog *before;                 /* NULL: nothing */
    u64 bytes;                          /* with all those before */
    Store *base;                        /* INK_BASE, always the first: pixels nobody remembers how they were made */
    double m[9];                        /* INK_MOVE: all that is before goes there. INK_STROKE: from where the hand was to the layer */
    Brush brush;                        /* INK_STROKE, as the rest; its nib and its sway are held here */
    Swaying *sway;
    bool keep;                          /* what was transparent stays so */
    Cover *within;                      /* what was selected, or NULL */
    int w, h;                           /* past that there is nothing painted */
    float box[4];                       /* where its dabs may reach, before m */
    int n;
    float (*pt)[3];                     /* x, y, pressure */
} InkLog;

InkLog *ink_ref(InkLog *k);                   /* both accept NULL */
void ink_free(InkLog *k);
/* The three take `before`. */
InkLog *ink_base(Store *s);                /* takes it */
InkLog *ink_move(InkLog *before, const double m[static 9]);          /* NULL when it is seen in perspective: that is not remembered */
/* What `like` has besides points, that are copied. */
InkLog *ink_stroke(InkLog *before, const InkLog *like, const float (*pt)[3], int n);

/* From the first one to the last. mem_free. */
const InkLog **ink_list(const InkLog *last, int *n);
/* All of it after m, without perspective, in the tiles that box touches. smooth: how what has only pixels is made
   bigger. most: how many pixels may be covered, counting each as many times as it is. NULL: there would be more. */
Store *ink_draw(const InkLog *k, const double m[static 9], const int box[4], bool smooth, double most);
/* Those pixels after a, that are drawn again if it is known how they were made. */
Store *ink_affine(const Store *s, const Affine *a, bool smooth, int tw, int th);

/* The dabs of a stroke seen through m. */
typedef void (*InkDab)(void *ctx, float x, float y, float r, float alpha, double way);
void ink_walk(const InkLog *stroke, InkDab put, void *ctx);

#endif
