/* A length in a field: in the unit of the project, or in how much of the canvas it is. Any
   other may be written, "2 in" or "50%". */
#ifndef IRO_CANVAS_LENGTH_H
#define IRO_CANVAS_LENGTH_H

#include "doc/document.h"
#include "ui/ui.h"

/* px: in pixels of the picture; whole: what 100% is. True when it changed. */
bool length_field(u32 id, Rect r, const Project *p, double *px, double whole, double lo, double hi);
void length_text(const Project *p, double px, double whole, char *out, size_t cap);
/* What fields show: the unit of the project or % */
void length_switch(u32 id, Rect r, const Project *p);

#endif
