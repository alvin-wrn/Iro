/* Controls. Each one draws itself and says what happened to it. They are small on
   purpose: panels hold many of them. */
#ifndef IRO_UI_WIDGETS_H
#define IRO_UI_WIDGETS_H

#include "ui/ui.h"

/* The height of every control, and the gap between two rows of them, in dp. */
#define ROW_H 22.f
#define ROW_GAP 4.f
#define BUTTON_H 26.f

typedef enum { BUTTON_PLAIN, BUTTON_PRIMARY, BUTTON_QUIET } ButtonKind;

float button_width(const char *label);
bool button(u32 id, Rect r, const char *label, ButtonKind kind, bool enabled);
bool icon_button(u32 id, Rect r, const char *icon, const char *tip, bool on);
bool small_button(u32 id, Rect r, const char *icon, const char *tip, bool enabled);     /* for bars of panels */
bool toggle(u32 id, Rect r, const char *label, bool *v);        /* a whole row */
/* One of several, side by side. Bit i of `off` disables option i. */
bool segments(u32 id, Rect r, const char *const *labels, int n, int *v, u32 off);
/* A row that can be chosen, with an optional second line. */
bool choice_row(u32 id, Rect r, const char *label, const char *detail, bool on);

/* A value in one row: the name and the number are over the bar itself. The left
   button puts it where the mouse is; the right one moves it from where it was,
   ten times slower with Shift. A click on the number, or two anywhere, lets it be
   typed. curve > 1 gives more room to small values. */
bool slider(u32 id, Rect r, const char *label, double *v, double lo, double hi, double curve, const char *unit);

/* The name at the left and the control at the right. When that is a number, dragging the name
   sideways changes it: ten times more with Shift, ten times less with Alt. */
Rect labelled(Rect *c, const char *label, float label_width);
void field_name(Rect r, const char *label);     /* the same for a name that is anywhere before the field, in its row */
/* For those who draw their own fields: the one in r, right after its name. step: for each dp. */
bool field_drag(u32 id, Rect r, double *v, double lo, double hi, double step);
double field_step(int decimals);
u32 field_gesture(void);                /* what is dragged is one thing to undo: its gesture, or 0 */

/* A list that opens. groups[i], if given, puts gaps between options. */
bool dropdown(u32 id, Rect r, const char *const *names, int n, const u8 *groups, int *v);

/* True when the text was accepted: Enter, Tab, which goes on to the next one, or
   leaving the field. */
bool text_field(u32 id, Rect r, char *buf, size_t cap, Align align);
/* For one that begins with a number: up and down move it, and it stays open. */
bool typed_number(u32 id, Rect r, char *buf, size_t cap, Align align);
void text_field_begin(u32 id, const char *s);           /* as if it had been clicked */
/* What is searched for: buf follows each key. True when it changed. */
bool search_field(u32 id, Rect r, char *buf, size_t cap, const char *hint);
bool text_field_open(u32 id);                           /* it is being typed in */
bool number_field(u32 id, Rect r, double *v, double lo, double hi, int decimals, const char *unit);

/* Scrolling: begin gives the rectangle to lay things out in, already moved. */
typedef struct { float y, height; } Scroll;
Rect scroll_begin(u32 id, Rect r, Scroll *s);
void scroll_end(u32 id, Rect r, Scroll *s, float content_height);

#endif
