/* The tip of a brush: how much it paints at each distance from its centre. */
#ifndef IRO_DOC_TIP_H
#define IRO_DOC_TIP_H

#include "core/base.h"

#define TIP_POINTS 32
#define TIP_TABLE 256

/* Points from the centre, at 0, to the edge, at 1, with what each one paints, from 0 to 1. The
   curve goes through all of them, never over the highest nor under the lowest of two that are
   together, and it is flat at both ends. n is 0 when there is none, or 2 at least. */
typedef struct { int n; float at[TIP_POINTS][2]; } BrushTip;

typedef enum { TIP_HARD, TIP_MEDIUM, TIP_SOFT, TIP_AIR, TIP_RING, TIP_HOLLOW, TIP_SHAPES } TipShape;
extern const char *const tip_ids[TIP_SHAPES];           /* also "tip.<id>" in the texts */
BrushTip tip_like(TipShape s);
int tip_which(const BrushTip *t);                       /* the shape that is just like it, or -1 */

void tip_table(const BrushTip *t, float out[TIP_TABLE + 1]);        /* at i / TIP_TABLE */
int tip_add(BrushTip *t, float x, float y);             /* its place, or -1 */
void tip_remove(BrushTip *t, int i);                    /* the ends stay */
void tip_move(BrushTip *t, int i, float x, float y);    /* between those beside it; the ends only up and down */

#endif
