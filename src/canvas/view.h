/* What part of the picture is on the screen, and how big. Each canvas keeps its
   own while the project is open. */
#ifndef IRO_CANVAS_VIEW_H
#define IRO_CANVAS_VIEW_H

#include "doc/document.h"
#include "ui/ui.h"

typedef struct {
    Rect box;                   /* where it is seen, on the window */
    float zoom;                 /* pixels of the window for one of the picture */
    float ax;                   /* how much wider than high each pixel is seen */
    float ox, oy;               /* the corner of the picture, from that of the box */
} View;

extern View view_now;

static inline float view_x(double x) { return view_now.box.x0 + view_now.ox + (float)(x * view_now.zoom * view_now.ax); }
static inline float view_y(double y) { return view_now.box.y0 + view_now.oy + (float)(y * view_now.zoom); }
static inline float view_back_x(float sx) { return (sx - view_now.box.x0 - view_now.ox) / (view_now.zoom * view_now.ax); }
static inline float view_back_y(float sy) { return (sy - view_now.box.y0 - view_now.oy) / view_now.zoom; }
static inline float view_aspect(void) { return view_now.ax; }
static inline double view_reach(double range) { return range * ui_scale() / view_now.zoom; }    /* dp to pixels of the picture */

void view_place(const Canvas *c, Rect box);             /* each time it is drawn */
void view_pan(float dx, float dy);
void view_zoom(float factor, float sx, float sy);       /* keeps that point of the window still */
void view_zoom_center(float factor);
void view_fit(void);
void view_actual_size(void);
void view_hand(bool on);                                /* while the space bar is down */
bool view_has_hand(void);

#endif
