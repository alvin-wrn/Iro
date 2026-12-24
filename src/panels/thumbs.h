/* Miniatures of layers and canvases on the screen. */
#ifndef IRO_PANELS_THUMBS_H
#define IRO_PANELS_THUMBS_H

#include "doc/document.h"
#include "ui/ui.h"

/* That of something w by h, in the middle of r. paper: what is behind, 0 = none. */
void thumb_draw(Rect r, u32 id, Thumb *t, int w, int h, u32 paper);
/* The panel is not in view any more: nobody needs to keep them up to date. */
void thumbs_rest(bool layers);

#endif
