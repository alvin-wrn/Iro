/* The window for choosing a font, which changes what is being written at once. */
#ifndef IRO_TOOLS_FONT_PICKER_H
#define IRO_TOOLS_FONT_PICKER_H

#include "media/fonts.h"

void font_picker_open(const char *family, const char *style, void (*chosen)(const FontFace *f));
/* The one of that family most like that style; NULL when it is not known (yet). */
const FontFace *font_like(const char *family, const char *style);

#endif
