/* Layers that show what another one has: a copy, or a mirror, that is always up to date. */
#ifndef IRO_DOC_LIVE_H
#define IRO_DOC_LIVE_H

#include "doc/transform.h"

/* Says again how each one is seen from the other: after changing its numbers, or its guide.
   Those whose layer is gone become their own. */
void live_place(Canvas *c, double aspect);
/* It is seen in this other way from now on; whatever cannot be told with its numbers is lost. */
void live_set(Live *v, const double m[6]);
/* The other one went there, and this one with it. */
void live_carry(Live *v, const Affine *a);
/* Makes again those that are not of what there is now. */
void live_make(Canvas *c);
/* The pixels of the other one changed in that box: takes them, and says where in `box` of this one. */
void live_again(const Canvas *c, const Layer *l, const int from[4], int box[4]);
/* From this one back to the other. */
Affine live_back(const Live *v);

#endif
