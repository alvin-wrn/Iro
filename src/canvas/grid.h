/* What is laid over the picture to help composing it: a grid, and the lines of
   the thirds, the golden ratio and others. Nothing of it is in the picture. */
#ifndef IRO_CANVAS_GRID_H
#define IRO_CANVAS_GRID_H

#include "canvas/view.h"

void grid_draw(const Canvas *c);

/* The golden spiral in the box from 0 to 1 on both sides: n points, the first at a corner. */
void grid_spiral(int turn, int n, float (*xy)[2]);

#endif
