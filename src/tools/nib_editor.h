/* The shape of a brush, by hand: its silhouette is drawn in the matrix, and how much each place
   of it paints is modelled as a relief, with a few points that come out of the silhouette. */
#ifndef IRO_TOOLS_NIB_EDITOR_H
#define IRO_TOOLS_NIB_EDITOR_H

#include "doc/nib.h"
#include "ui/ui.h"

/* At the top of r. id: 0 or 1, for each of the brushes that have one. high: how much
   the matrix may take, or 0 to be as wide as r. */
void nib_editor(Rect *r, int id, Nib **nib, float high);
void nib_editor_open(int id, Nib **nib);        /* the same, large, in a window of its own */

void nib_editor_put(int id, Nib **nib, Nib *now);        /* takes it, in the place of the one there was: that can be undone */

#endif
