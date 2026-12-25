/* Bringing in what others made: pictures, and files dropped or pasted. */
#ifndef IRO_APP_BRING_H
#define IRO_APP_BRING_H

#include "core/base.h"

void bring_place(void);                         /* asks which picture, for a new layer */
void bring_paste(void);
bool bring_can_paste(void);
/* Each path ended by a zero, and one more at the end. Projects are opened, pictures
   become layers (or a project, when there is none) and fonts go with the project. */
void bring_files(const char *paths, float x, float y);

/* What is selected of the active layer, or all of it, to the clipboard. */
void bring_copy(void);

#endif
