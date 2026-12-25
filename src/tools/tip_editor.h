/* A graph of how much a brush paints from its centre to its edge, to be drawn by hand. */
#ifndef IRO_TOOLS_TIP_EDITOR_H
#define IRO_TOOLS_TIP_EDITOR_H

#include "doc/tip.h"
#include "ui/ui.h"

/* At the top of r. id: 0 or 1, for each of the brushes that have one. */
void tip_editor(Rect *r, int id, BrushTip *t);

#endif
