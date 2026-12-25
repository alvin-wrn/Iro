/* The window. Windows gives it no frame: moving, resizing from every side and
   corner, maximising and snapping are done here. */
#ifndef IRO_WINDOW_WINDOW_H
#define IRO_WINDOW_WINDOW_H

#include "core/base.h"
#include "platform/win.h"

typedef struct {
    void (*resized)(int w, int h);
    void (*scaled)(float scale);
    void (*key)(int vk);                /* before the interface sees it */
    void (*key_up)(int vk);
    void (*surroundings)(void);        /* the power, the screens, or which one it is on */
    void (*tick)(void);                 /* work for the interface thread is waiting */
    bool (*closing)(void);              /* false: stay open */
    void (*dropped)(const char *paths, float x, float y);       /* files; each path ended by a zero, and one more at the end */
} WindowEvents;

typedef struct { int x, y, w, h; bool maximized; } Placement;

/* A placement of zero size is centred. Sizes are in units of 1/96 inch. */
HWND window_create(const WindowEvents *ev, Placement p, int min_w, int min_h);
void window_show(bool maximized);
HWND window_handle(void);
float window_scale(void);
void window_wake(void);                 /* from any thread */
void window_set_min(int w, int h);
void window_resize_centered(int w, int h);
Placement window_placement(void);

/* For the title bar. */
void window_begin_move(void);           /* the left button went down on it */
void window_toggle_maximized(void);
void window_minimize(void);
void window_close(void);
bool window_is_maximized(void);
bool window_is_minimized(void);
bool window_is_active(void);

/* Waits for a message or for some seconds (negative: no limit), and handles
   everything that has arrived. False when the program has to end. */
bool window_pump(double wait);
int window_refresh_rate(void);
double window_last_input(void);         /* when the mouse or the keyboard was used, on Iro's clock */

#endif
