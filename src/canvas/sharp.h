/* From close, what can be drawn at any size is drawn again at that of the screen, and goes
   over the tiles of the picture. It is made apart: meanwhile, what there is stays. */
#ifndef IRO_CANVAS_SHARP_H
#define IRO_CANVAS_SHARP_H

#include "canvas/view.h"

/* whole: the page on the screen; see: the part of it in view, as if it were straight.
   shown: which version of a tile of the picture is on the screen now. */
void sharp_draw(const Canvas *c, Turned whole, Rect see, LONG (*shown)(int tile));
void sharp_forget(void);

#endif
