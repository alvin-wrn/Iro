/* What there is between scattered points: how much of each one, in any place. */
#ifndef IRO_CORE_SCATTER_H
#define IRO_CORE_SCATTER_H

#include "core/base.h"

typedef struct Scatter Scatter;

/* tip: how round each one is, in the same units as the points. */
Scatter *scatter_new(const float (*at)[2], int n, double tip);
void scatter_free(Scatter *s);
/* w: n numbers that add up to 1, none of them negative. room: n + 1 more, to work with. */
void scatter_at(const Scatter *s, float x, float y, float *w, float *room);

#endif
