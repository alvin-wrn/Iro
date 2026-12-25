/* Shapes made of guides and of what ties them, so that they stay what they are when any of it
   is moved: the sides of a rectangle, a regular polygon in its circle. */
#ifndef IRO_DOC_RIG_H
#define IRO_DOC_RIG_H

#include "doc/edit.h"

#define RIG_SIDES 64

/* What has to be done, in order. Each edit is given away: by whoever does them. */
typedef VEC(Edit) Rig;

/* middle: with a diagonal too, whose middle is that of the rectangle; dragging it takes all of it. */
bool rig_rectangle(Rig *o, const Project *p, const char *name, double x0, double y0, double x1, double y1, bool middle);
/* A corner of it is there; the circle that goes through all of them is one more guide. */
bool rig_polygon(Rig *o, const Project *p, const char *name, double cx, double cy, double x, double y, int sides);
/* A line that is always this long. fixed: with a dimension that says it. */
u32 rig_line(Rig *o, Guide g, bool fixed);

/* All of them, undone at once. */
void rig_do(Rig *o);

#endif
