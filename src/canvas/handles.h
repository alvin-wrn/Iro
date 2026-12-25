/* The frame of the active layer, or of what is selected of it, with handles to scale and to turn
   it by dragging. With the tool that moves it is always there; with any other, from when a layer is
   chosen until the canvas is pressed somewhere else. Alt: from the middle; Shift: without keeping the
   shape; Ctrl: the corner goes where it wants, and a side slants. */
#ifndef IRO_CANVAS_HANDLES_H
#define IRO_CANVAS_HANDLES_H

#include "canvas/view.h"

/* Before anything else looks at the mouse: true when it is taken. idle: nobody else has it. */
bool handles_mouse(const Canvas *c, bool idle);
void handles_show(u32 layer);        /* it was just chosen */
void handles_draw(const Project *p, const Canvas *c);

/* What a drag does to a box: for the edit that scales. hx, hy: which handle, -1, 0 or 1; x, y: where it
   is now. even: as wide as it is high, by a side too; middle: from the middle, and not from the other side. */
typedef struct { double sx, sy, dx, dy; } Stretch;
Stretch handles_stretch(const int box[4], int hx, int hy, double x, double y, bool even, bool middle);

/* The other one: where the corners go, by rows, when that handle moves that far. middle: the opposite
   one goes the other way; straight: only along one axis. Both, for a corner: its neighbour is its mirror,
   and what is seen goes away to one side. */
void handles_bend(const int box[4], int hx, int hy, double dx, double dy, bool middle, bool straight, double to[4][2]);

#endif
