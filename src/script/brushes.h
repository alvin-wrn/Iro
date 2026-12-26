/* The brush of paint() and erase(): one of those that are kept, a shape written
   point by point, and how it changes as it goes. */
#ifndef IRO_SCRIPT_BRUSHES_H
#define IRO_SCRIPT_BRUSHES_H

#include "app/brush_book.h"
#include "doc/paint.h"
#include "script/script.h"

#define BRUSH_LABELS " start size radius hardness opacity flow spacing tip shape brush angle skew_x skew_y scale width height fade "

/* `hold` is what it is made of, and goes with brush_leave after painting, also when it fails. */
bool brush_read(Script *s, const Value *arg, int n, Brush *b, BrushSet *hold);

#endif
