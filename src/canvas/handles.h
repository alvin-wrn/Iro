/* The frame of the active layer, or of what is selected of it, with handles to scale and to turn
   it by dragging. It is there while Alt is down, whatever the tool. */
#ifndef IRO_CANVAS_HANDLES_H
#define IRO_CANVAS_HANDLES_H

#include "canvas/view.h"

/* Before anything else looks at the mouse: true when it is taken. idle: nobody else has it. */
bool handles_mouse(const Canvas *c, bool idle);
void handles_draw(const Project *p, const Canvas *c);

/* What a drag does to a box: for the edit that scales. hx, hy: which handle, -1, 0 or 1; x, y: where it
   is now. even: both sides alike, for a corner; middle: from the middle, and not from the other side. */
typedef struct { double sx, sy, dx, dy; } Stretch;
Stretch handles_stretch(const int box[4], int hx, int hy, double x, double y, bool even, bool middle);

#endif
