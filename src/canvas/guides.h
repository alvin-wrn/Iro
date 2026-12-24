/* Guides on the canvas: drawn, pulled out of the rulers, moved and thrown away. */
#ifndef IRO_CANVAS_GUIDES_H
#define IRO_CANVAS_GUIDES_H

#include "canvas/view.h"

/* The rulers are empty rectangles when there are none. `free`: the mouse is not
   doing anything else. can_take: guides may be moved now. True while the mouse
   is theirs. */
bool guides_mouse(const Project *p, const Canvas *c, Rect top, Rect left, bool free, bool can_take);
void guides_draw(const Project *p, const Canvas *c);

/* "12.5 mm" */
const char *guides_text(const Project *p, double at);

#endif
