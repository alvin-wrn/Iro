/* Dimensions and constraints in the panels: a row of the list of layers, and the properties of the one that is chosen. */
#ifndef IRO_PANELS_TIE_PROPS_H
#define IRO_PANELS_TIE_PROPS_H

#include "canvas/ties.h"

const Relation *tie_chosen(const Canvas *c);
bool tie_touches(const Canvas *c, const Relation *r, u32 layer);        /* that layer or what goes with it; with 0, none of them */
int ties_of(const Canvas *c, u32 layer);        /* how many */
/* r: past its indent. layer: that of the folder it is in, that is not said again. */
void tie_row(const Project *p, const Canvas *c, const Relation *r, u32 layer, Rect all, Rect in_);
float tie_props(Rect r, const Project *p, const Canvas *c, const Relation *t);

#endif
