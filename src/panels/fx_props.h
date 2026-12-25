/* The effects of a layer: which one is chosen in the list of layers, what is done with
   them there, and the properties of each. */
#ifndef IRO_PANELS_FX_PROPS_H
#define IRO_PANELS_FX_PROPS_H

#include "doc/document.h"
#include "ui/ui.h"

/* Those of a layer as they have to be shown: while one is being changed, they go ahead of
   the project. NULL: none. */
const Effects *fx_of(const Canvas *c, const Layer *l);

int fx_picked(const Canvas *c);                         /* the one chosen, of the active layer; or -1 */
void fx_pick(const Canvas *c, u32 layer, int i);        /* its layer becomes the active one; -1: none */

void fx_add(Fx f);                                      /* over the others of the active layer, and it is chosen */
void fx_turn(const Canvas *c, u32 layer, int i);        /* shown, or not */
void fx_turn_all(const Canvas *c, u32 layer, bool on);
void fx_remove(const Canvas *c, u32 layer, int i);
/* To another place, from the one that is done first, of the same layer or of another one. */
void fx_move(const Canvas *c, u32 from, int i, u32 to, int at, bool copy);

/* Draws the properties of one from the top of the rectangle, and returns the height they use. */
float fx_props(Rect r, const Canvas *c, int i);

extern const char *const fx_icons[FX_KINDS];

#endif
