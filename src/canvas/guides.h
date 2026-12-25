/* Guides on the canvas: drawn, pulled out of the rulers, moved, turned and thrown away. */
#ifndef IRO_CANVAS_GUIDES_H
#define IRO_CANVAS_GUIDES_H

#include "canvas/view.h"

/* What of a guide the mouse holds. The body of an arc is its radius. */
typedef enum { PART_BODY, PART_MIDDLE, PART_TURN, PART_FROM, PART_TO } GuidePart;

/* The rulers and their corner are empty rectangles when there are none. `free`:
   the mouse is not doing anything else. can_take: guides may be moved now. True
   while the mouse is theirs. */
bool guides_mouse(const Project *p, const Canvas *c, Rect top, Rect left, Rect corner, bool free, bool can_take);
/* A new one, held by that part until the button is up. */
void guides_pull(Guide g, GuidePart part);
void guides_draw(const Project *p, const Canvas *c, bool handles);

/* "12.5 mm" */
const char *guides_text(const Project *p, double at);

#endif
