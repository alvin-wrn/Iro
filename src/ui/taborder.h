/* Which field comes after which: Tab goes to the next one of its view, and with
   Shift to the one before. The order is that in which they are drawn. */
#ifndef IRO_UI_TABORDER_H
#define IRO_UI_TABORDER_H

#include "ui/ui.h"

/* Each field, each time it is drawn. True when Tab has come to it: it has to open
   with all of it chosen. */
bool tab_turn(u32 id);
void tab_from(u32 id, bool backwards);
void tab_first(bool backwards);         /* of the view that is running: nobody has the keyboard */
/* Where the one it came to is; for the list that has it to move until it is seen. */
void tab_seen(Rect r);
bool tab_wanted(Rect *r);               /* once */

#endif
