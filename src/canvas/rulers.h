/* The two rulers, at the top and at the left of the canvas. */
#ifndef IRO_CANVAS_RULERS_H
#define IRO_CANVAS_RULERS_H

#include "canvas/view.h"

#define RULER 16.f              /* dp */

void rulers_draw(const Project *p, Rect top, Rect left, Rect corner);

/* Distance between two numbers: the first of 1, 2, 5, 10... (or, in inches,
   halves of one) units that takes at least `least` pixels. *parts: in how many
   it is divided, each of no less than least / 12. */
double ruler_step(Unit u, double px_per_unit, double least, int *parts);

#endif
