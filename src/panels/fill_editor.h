/* The properties of a colour over a layer: its stops, and where they fall. */
#ifndef IRO_PANELS_FILL_EDITOR_H
#define IRO_PANELS_FILL_EDITOR_H

#include "doc/effects.h"
#include "ui/ui.h"

/* dragged: what changed is one more step of the same gesture. */
bool fill_editor(Rect *c, Fx *f, int i, u32 layer, bool *dragged);

#endif
