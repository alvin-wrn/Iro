/* Lines of text with the fonts of the system: measuring, and finding each
   letter already drawn in the atlas. */
#ifndef IRO_GFX_TEXT_H
#define IRO_GFX_TEXT_H

#include "gfx/atlas.h"
#include "gfx/font.h"

typedef enum { FONT_REGULAR, FONT_STRONG, FONT_MONO, FONT_KINDS } FontKind;

float text_width(FontKind kind, float px, const char *s);
float text_width_n(FontKind kind, float px, const char *s, size_t bytes);

/* Walks a line. Between text_begin and the last text_next nothing else may be
   added to the atlas by the caller. */
typedef struct {
    const char *s, *end;
    FontKind kind;
    float px, x;
    int prev, prev_font;
} TextRun;
void text_begin(TextRun *r, FontKind kind, float px, float x, const char *s, size_t bytes);
/* *item may come back NULL for a space. x is where to put the item, in whole pixels. */
bool text_next(TextRun *r, const AtlasItem **item, float *x);

/* A few letters of any other font, drawn as one thing. id: always the same for that font. */
const AtlasItem *text_sample(const Font *f, u64 id, float px, const char *s);

#endif
