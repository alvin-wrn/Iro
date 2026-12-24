/* The picture itself, on the screen. */
#ifndef IRO_CANVAS_PICTURE_H
#define IRO_CANVAS_PICTURE_H

#include "canvas/view.h"

void picture_draw(const Canvas *c);     /* where view_now says */
void picture_forget(void);              /* there is no canvas any more */
/* The colour seen there, or false when it is outside or empty. */
bool picture_pick(const Canvas *c, int x, int y, u32 *rgb);

#endif
