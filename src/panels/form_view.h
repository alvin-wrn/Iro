/* The drawing of a letter made by hand, over the interface. */
#ifndef IRO_PANELS_FORM_VIEW_H
#define IRO_PANELS_FORM_VIEW_H

#include "doc/form.h"
#include "ui/ui.h"

/* Filled, inside of r: x, y is where the 0, 0 of the letter goes, and `size` the pixels of one of its sizes. */
void form_draw(Rect r, const Form *f, float x, float y, float size, u32 color);

#endif
