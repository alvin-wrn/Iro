/* Rows that can be chosen, given another name and put in another order. */
#ifndef IRO_UI_LIST_H
#define IRO_UI_LIST_H

#include "ui/ui.h"

typedef struct { u32 held, renaming; float px, py; bool dragging; } List;

/* Draws the background of a row and says what happened to it. hit: the part that
   answers, without the buttons that may be on it. */
Act list_row(List *l, u32 item, Rect r, Rect hit, bool on);

/* After all the rows: true when the one that was dragged has to go to gap *slot,
   from 0 to n. */
bool list_moved(List *l, Rect first, float step, int n, u32 *item, int *slot);

/* The name of a row, or a field to change it. True when there is a new one. */
void list_rename(List *l, u32 item, const char *name);
bool list_name(List *l, u32 item, Rect r, char *name, size_t cap, u32 color, bool strong);

#endif
