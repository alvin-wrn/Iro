/* The edge of what is selected, on the screen. */
#ifndef IRO_CANVAS_ANTS_H
#define IRO_CANVAS_ANTS_H

#include "canvas/view.h"

void ants_draw(const Canvas *c);
/* A line of the same kind, in pixels of the window; *along: how much is drawn so far. */
void ants_line(float x0, float y0, float x1, float y1, float *along);

#endif
