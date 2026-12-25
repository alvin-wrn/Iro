/* The properties of a guide: its name, its colour, where it is and its shape. */
#ifndef IRO_PANELS_GUIDE_PROPS_H
#define IRO_PANELS_GUIDE_PROPS_H

#include "doc/document.h"
#include "ui/ui.h"

/* Draws them from the top of the rectangle, and returns the height they use. */
float guide_props(Rect r, const Project *p, const Canvas *c, int guide);

#endif
