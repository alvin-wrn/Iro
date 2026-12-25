/* What is laid over the picture to help composing it: a grid, and the lines of
   the thirds, the golden ratio and others. Nothing of it is in the picture. */
#ifndef IRO_CANVAS_GRID_H
#define IRO_CANVAS_GRID_H

#include "canvas/view.h"

void grid_draw(const Canvas *c);

#define GOLDEN 1.6180339887498949f
#define SPIRAL_TURNS 9          /* quarters of the spiral: the next would be smaller than a pixel */

/* The golden spiral lives in a golden rectangle and in no other: this is the largest
   that fits in w by h, in the middle, lying along the longer side. In pixels. */
Rect grid_golden(float w, float h);
/* The spiral in the box from 0 to 1 on both sides of that rectangle: n points, the
   first at a corner. cut, if given: the lines that take a square from what is left,
   x0 y0 x1 y1 each. */
void grid_spiral(int turn, int n, float (*xy)[2], float (*cut)[4]);

#endif
