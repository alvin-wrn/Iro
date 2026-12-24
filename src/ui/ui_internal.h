/* Between views.c and draw.c only. */
#ifndef IRO_UI_INTERNAL_H
#define IRO_UI_INTERNAL_H

#include "ui/ui.h"

typedef VEC(Cmd) CmdVec;

void draw_begin(CmdVec *out, Rect clip);

#endif
