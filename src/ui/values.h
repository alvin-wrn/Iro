/* Properties as they are laid out in panels: a name and its number, two in a row when there is
   room for them, under titles that fold. */
#ifndef IRO_UI_VALUES_H
#define IRO_UI_VALUES_H

#include "ui/widgets.h"

#define SECTION_GAP 14.f                /* over each title: what says that another thing begins, in dp */

/* A title, with room over it. A click folds what comes after; false while it is folded. The key,
   of the language file, is also what is remembered. */
bool section(Rect *c, const char *key);
int sections_folded(void);              /* for the file of settings */
const char *section_folded(int i);
void section_fold(const char *key, bool on);

/* A flow of values: each one goes in the next half of a row, or takes it all if its name is long. */
typedef struct { Rect *c, row; int cols, at; } Values;
Values values(Rect *c, int most);       /* no more than those in a row */
Rect value_place(Values *f, const char *label);

/* Its name at the left, that is dragged sideways to change it without end: ten times more with
   Shift, ten times less with Alt. The number is typed, and Ctrl with the wheel moves it.
   grows: what is large changes faster, as sizes do. */
bool value_field(u32 id, Rect r, const char *label, double *v, double lo, double hi, bool grows, const char *unit);
bool value_short(u32 id, Rect r, const char *label, float name, double *v, double lo, double hi, const char *unit);      /* name: room for it, in dp */
bool value_next(Values *f, u32 id, const char *label, double *v, double lo, double hi, bool grows, const char *unit);

#endif
