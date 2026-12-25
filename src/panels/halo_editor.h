/* The plane where a halo is drawn, and all that goes with it. */
#ifndef IRO_PANELS_HALO_EDITOR_H
#define IRO_PANELS_HALO_EDITOR_H

#include "doc/effects.h"
#include "ui/ui.h"

/* The one at place i of the effects of a layer, from the top of c. True when it changed;
   *dragged: while something is being moved, and more changes may follow. */
bool halo_editor(Rect *c, Fx *f, int i, u32 layer, bool *dragged);

#endif
