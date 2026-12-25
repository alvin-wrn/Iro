/* Where the weight of a composition is. A place weighs for how far it is from the ground (the
   colour there is most of, above all at the edges), for how it differs from what is around it at
   three sizes, and for having more colour than the ground, warm ones a bit more. It is a measure
   and not what somebody would say: it does not know that a face is a face. */
#ifndef IRO_ANALYSIS_WEIGHT_H
#define IRO_ANALYSIS_WEIGHT_H

#include "analysis/look.h"

typedef struct {
    int w, h;
    float *map;                 /* of each place, from 0 to 1, the heaviest */
    bool any;                   /* false: it is all the same */
    double x, y;                /* the centre of gravity, from 0 to 1 */
    double lean_x, lean_y;      /* how far it is from the middle, from -1 to 1: right and down are positive */
    double left, top;           /* the part that is there, from 0 to 1 */
    double spread;              /* how far from its centre it is, in halves of the diagonal */
} Weight;

void weight_make(Weight *o, const Look *l);
void weight_free(Weight *o);

#endif
