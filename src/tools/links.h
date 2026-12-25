/* What ties a layer to others: moving with one, or saying the same as another text. */
#ifndef IRO_TOOLS_LINKS_H
#define IRO_TOOLS_LINKS_H

#include "ui/ui.h"

/* For the active layer, at the top of c. */
void link_follow(Rect *c);
void link_text(Rect *c);                /* nothing, if it is not a text */

#endif
