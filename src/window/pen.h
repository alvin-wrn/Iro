/* The pen of a tablet. Windows also turns what it does into what a mouse would do, and that
   is what moves the interface; from here come its pressure and the places in between. */
#ifndef IRO_WINDOW_PEN_H
#define IRO_WINDOW_PEN_H

#include "core/base.h"
#include "platform/win.h"

void pen_message(HWND h, WPARAM w);             /* of the pointer: it went down, or moved */
/* For each message of the mouse: is it the pen that is moving it? */
bool pen_is_it(float *pressure, bool *eraser);

#endif
