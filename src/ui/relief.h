/* A round piece of land seen from above and from one side, that can be turned with the wheel
   of the mouse pressed. Its places go from -1 to 1, with y towards the back, and its heights
   from 0 to 1. */
#ifndef IRO_UI_RELIEF_H
#define IRO_UI_RELIEF_H

#include "ui/ui.h"

typedef struct { float yaw, pitch; bool turning; float x, y; } Relief;         /* degrees; pitch: from 0, at its height, to 90, from above */
#define RELIEF_USUAL { 0, 30, false, 0, 0 }

/* Where it is on the screen: its middle and its radius. */
typedef struct { float cx, cy, r; } Ground;

/* Dragging with the wheel; two clicks: as it was. True while it turns. */
bool relief_turn(Relief *v, u32 id, Rect r);
bool relief_same(const Relief *a, const Relief *b);
void relief_put(const Relief *v, const Ground *g, float x, float y, float height, float *sx, float *sy);
float relief_rise(const Relief *v, const Ground *g);     /* pixels from the ground to 1, to drag a height */

/* What there is in a place: a premultiplied BGRA colour, and its height is how opaque it is. */
typedef void (*ReliefLook)(const void *of, float x, float y, float out[4]);
/* w by w pixels, that go in a square around its middle; r: its radius in them. From the thread of the interface. */
void relief_paint(const Relief *v, u32 *out, int w, float r, ReliefLook look, const void *of);
/* The place of it that is seen there. */
bool relief_pick(const Relief *v, const Ground *g, ReliefLook look, const void *of, float sx, float sy, float *x, float *y);

void relief_knob(float x, float y, float r, u32 color, bool on, float alpha);

#endif
