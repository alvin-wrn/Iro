/* The curves of how a brush changes as it goes, one at a time. */
#ifndef IRO_TOOLS_SWAY_EDITOR_H
#define IRO_TOOLS_SWAY_EDITOR_H

#include "doc/sway.h"
#include "ui/ui.h"

/* At the top of r. id: 0 or 1, for each of the brushes that have them. */
void sway_editor(Rect *r, int id, Sway *all);

#endif
