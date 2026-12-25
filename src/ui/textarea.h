/* Several lines of text of a program, in letters that are all as wide. */
#ifndef IRO_UI_TEXTAREA_H
#define IRO_UI_TEXTAREA_H

#include "core/editing.h"
#include "ui/ui.h"

typedef struct {
    Editing e;                          /* text_area_set before anything else */
    float x, y;                         /* how far it is scrolled */
    bool drag, look;                    /* look: the caret has to be seen */
} TextArea;

#define AREA_LINE 17.f                  /* the height of one, in dp */
#define AREA_TEXT 12.5f

void text_area_set(TextArea *t, const char *s);
int text_area_lines(const TextArea *t);
/* Where the main caret is, from 0. */
int text_area_line(const TextArea *t);
/* True when the text changed. What Enter does is of who calls, that has to look at that key before. */
bool text_area(u32 id, Rect r, TextArea *t, const char *hint);
/* n bytes of one line, each word as what it is: names, texts, numbers... Returns its width. */
float draw_code(float x, float y, const char *s, size_t n);

#endif
