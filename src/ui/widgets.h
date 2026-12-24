/* Controls. Each one draws itself and says what happened to it. */
#ifndef IRO_UI_WIDGETS_H
#define IRO_UI_WIDGETS_H

#include "ui/ui.h"

typedef enum { BUTTON_PLAIN, BUTTON_PRIMARY, BUTTON_QUIET } ButtonKind;

float button_width(const char *label);
bool button(u32 id, Rect r, const char *label, ButtonKind kind, bool enabled);
bool icon_button(u32 id, Rect r, const char *icon, const char *tip, bool on);
bool toggle(u32 id, Rect r, const char *label, bool *v);        /* a whole row */
/* One of several, side by side. Bit i of `off` disables option i. */
bool segments(u32 id, Rect r, const char *const *labels, int n, int *v, u32 off);
/* A row that can be chosen, with an optional second line. */
bool choice_row(u32 id, Rect r, const char *label, const char *detail, bool on);

/* Name and value above, track below; the value can be typed. curve > 1 gives
   more room to small values. Needs dp(SLIDER_H) of height. */
#define SLIDER_H 40.f
bool slider(u32 id, Rect r, const char *label, double *v, double lo, double hi, double curve, const char *unit);

/* True when the text was accepted: Enter, or leaving the field. */
bool text_field(u32 id, Rect r, char *buf, size_t cap, Align align);

/* Scrolling: begin gives the rectangle to lay things out in, already moved. */
typedef struct { float y, height; } Scroll;
Rect scroll_begin(u32 id, Rect r, Scroll *s);
void scroll_end(u32 id, Rect r, Scroll *s, float content_height);

#endif
