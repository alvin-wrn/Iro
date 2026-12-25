/* Guides on the canvas: drawn, pulled out of the rulers, chosen, moved, turned and thrown away.
   Those that are chosen are in ties.pick. */
#ifndef IRO_CANVAS_GUIDES_H
#define IRO_CANVAS_GUIDES_H

#include "canvas/view.h"

/* What of a guide the mouse holds. The body of an arc is its radius. */
typedef enum { PART_BODY, PART_MIDDLE, PART_TURN, PART_FROM, PART_TO, PART_POINT, PART_KEY } GuidePart;       /* KEY: an end of a line that has them */
/* Which ones may be moved now: none, those that are chosen, or all. */
typedef enum { TAKE_NONE, TAKE_CHOSEN, TAKE_ALL } GuideTake;

/* The rulers and their corner are empty rectangles when there are none. `free`:
   the mouse is not doing anything else. True while the mouse is theirs. */
bool guides_mouse(const Project *p, const Canvas *c, Rect top, Rect left, Rect corner, bool free, GuideTake take);
void guides_draw(const Project *p, const Canvas *c, bool handles);

/* A new one, that is chosen. It takes its curve. */
u32 guides_add(Guide g);
int guides_chosen(const Canvas *c);     /* the last one that was, or -1 */
int guides_point(u32 guide);            /* the point of its curve that is, or -1 */

/* "12.5 mm"; and the key of the name of its kind */
const char *guides_text(const Project *p, double at);
const char *guides_kind(const Guide *g);

#define GUIDE_COLOR 0xFF3FB6D9u         /* the usual one: far from those of the interface and of most pictures */
static inline u32 guides_color(const Guide *g) { return g->color ? g->color : GUIDE_COLOR; }

/* For what is being drawn */
void guides_shape(const Guide *g, double aspect, u32 color);
void guides_dot(double x, double y, float size, u32 color);
void guides_thread(double x0, double y0, double x1, double y1, u32 color);     /* a thin line between two places */
void guides_label(const char *s);       /* beside the pointer */

#endif
