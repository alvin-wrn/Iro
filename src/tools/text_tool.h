/* What others may want to know of the texts on the canvas. From the interface thread. */
#ifndef IRO_TOOLS_TEXT_TOOL_H
#define IRO_TOOLS_TEXT_TOOL_H

#include "doc/origin.h"
#include "media/fonts.h"

/* The layer that is being written in, and the bytes that are chosen of it; 0: none is. */
u32 text_chosen(int *from, int *to);
/* The font of a text, that has to be freed; NULL while it is read, or without it. */
Typeface *text_face(const Origin *o);

#endif
