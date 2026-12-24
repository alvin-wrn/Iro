/* Moving and resizing by hand. Between window.c and frame.c only. */
#ifndef IRO_WINDOW_FRAME_H
#define IRO_WINDOW_FRAME_H

#include "platform/win.h"
#include "core/base.h"

/* Which side or corner is under a point: bits, 0 for none. */
enum { EDGE_LEFT = 1, EDGE_RIGHT = 2, EDGE_TOP = 4, EDGE_BOTTOM = 8 };
int frame_edge_at(HWND w, int x, int y, float scale);
LPCWSTR frame_edge_cursor(int edge);

/* Where the mouse is; the tests put their own. */
extern BOOL (WINAPI *frame_pointer)(POINT *);

void frame_begin_move(HWND w);
void frame_begin_resize(HWND w, int edge);
bool frame_busy(void);
void frame_drag(HWND w, SIZE least);        /* the mouse moved */
void frame_end(HWND w, bool cancelled);     /* the button went up, or Escape */

#endif
