/* What the files of the text tool share: text_tool.c is for writing, text_frame.c for the box and the
   curve on the canvas, and text_panel.c for the properties. */
#ifndef IRO_TOOLS_TEXT_EDIT_H
#define IRO_TOOLS_TEXT_EDIT_H

#include "doc/document.h"
#include "media/fonts.h"
#include "media/typeset.h"
#include "tools/tool.h"

/* What the properties are about: what is written, the text layer in use, or the next one. What it holds is of another. */
Origin text_subject(const Layer **layer);               /* NULL when it is not one that is only chosen */
bool text_writing(void);
void text_apply(const Origin *o, const FontFace *font); /* it holds what it needs of it */
const Typeset *text_laid(void);                         /* where all of that is; NULL when there is none, or not yet */
void text_fonts(void);                                  /* they are wanted from now on */


/* ---- text_frame.c ---- */

/* Another size for its box, staying where it is; 0: it has none that way. */
void frame_size(Origin *o, double wide, double high, const Typeset *t);
Origin *frame_place(const Origin *o, TextPlace place, const Typeset *t);       /* with a curve or an outline to begin with */
bool frame_down(const ToolEvent *e);    /* did it take something of it? */
bool frame_move(const ToolEvent *e);
bool frame_up(void);
bool frame_over(const ToolEvent *e, bool here);         /* draws it; true: the pointer is over something of it */
/* A drawing in use, whose line or inside is under the pointer. */
bool frame_drawing(const ToolEvent *e, TextPlace *place, double *along);

/* ---- text_panel.c ---- */

float text_options(Rect r, void *user);

#endif
