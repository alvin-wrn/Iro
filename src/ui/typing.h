/* What writing does the same way in every place where there is text: the fields,
   the console and the texts of the canvas. */
#ifndef IRO_UI_TYPING_H
#define IRO_UI_TYPING_H

#include "core/editing.h"

/* Left and right, with Ctrl by words and with Shift choosing. */
bool typing_sides(Editing *e);
/* All that changes the text or what is chosen of it: Backspace and Delete, with
   Ctrl a word; Ctrl+A all; Ctrl+D the word, and then the next one like it, and
   with Shift+L all of them; the clipboard; undo and redo; and what is typed.
   One line only when `lines` is not set. True when the text changed. */
bool typing_edit(Editing *e, bool lines);
/* The mouse: one click puts it, two choose the word and three the line; then it
   reaches as far as it is dragged, by words or lines if it began so. */
void typing_press(Editing *e, int at, int clicks);
void typing_reach(Editing *e, int at);
void typing_also(Editing *e, int at);           /* one more, or one less if it was there */

#endif
