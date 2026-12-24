/* TrueType fonts, read straight from the file mapped in memory. */
#ifndef IRO_GFX_FONT_H
#define IRO_GFX_FONT_H

#include "gfx/path.h"

typedef struct Font Font;

Font *font_open(const char *path, int face);    /* face: which one of a .ttc */
void font_close(Font *f);
int font_glyph(const Font *f, u32 cp);          /* 0 when the font does not have it */
float font_scale(const Font *f, float px);      /* font units to pixels */
int font_ascent(const Font *f);                 /* font units */
int font_descent(const Font *f);                /* negative */
int font_advance(const Font *f, int glyph);
int font_kern(const Font *f, int left, int right);
/* Outline in font units, y up. False when there is nothing to draw. */
bool font_outline(const Font *f, int glyph, Path *out, float box[4]);

#endif
