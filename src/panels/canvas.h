/* What part of the picture is on the screen, and how big. */
#ifndef IRO_PANELS_CANVAS_H
#define IRO_PANELS_CANVAS_H

#include "core/base.h"

void canvas_pan(float dx, float dy);
void canvas_zoom(float factor, float sx, float sy);     /* keeps that point of the window still */
void canvas_zoom_center(float factor);
void canvas_fit(void);
void canvas_actual_size(void);
float canvas_scale(void);
void canvas_new(int w, int h, u32 paper);               /* opens it in the panel */
void canvas_hand(bool on);                              /* while the space bar is down */

#endif
