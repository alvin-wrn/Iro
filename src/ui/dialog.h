/* A window over the workspace that has to be answered. One at a time. */
#ifndef IRO_UI_DIALOG_H
#define IRO_UI_DIALOG_H

#include "ui/ui.h"

typedef void (*DialogFn)(Rect content, void *user);

/* title is a key of the texts; the size is in dp and shrinks to the window. */
void dialog_open(const char *title, float w, float h, DialogFn fn, void *user);
void dialog_aside(void);                /* the one just opened goes low and darkens nothing: what is behind matters */
void dialog_close(void);
bool dialog_is_open(void);
void dialog_layout(void);               /* adds its view */

/* The buttons at the bottom, also with Enter and Escape. Call it last, with the
   strip that was cut for it at the beginning. `third`, on the left, may be NULL. */
typedef enum { DIALOG_STAY, DIALOG_YES, DIALOG_NO, DIALOG_THIRD } Answer;
#define DIALOG_FOOT 26.f
Answer dialog_foot(Rect foot, const char *yes, bool can, const char *third);

#endif
