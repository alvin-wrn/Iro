/* TrueType and OpenType fonts, read straight from the file mapped in memory. */
#ifndef IRO_GFX_FONT_H
#define IRO_GFX_FONT_H

#include "gfx/path.h"

typedef struct Font Font;

Font *font_open(const char *path, int face);    /* face: which one of a .ttc */
/* Over bytes that somebody else keeps for as long as it is open. */
Font *font_open_memory(const void *data, size_t n, int face);
int font_faces(const void *data, size_t n);     /* how many there are in a file */
void font_close(Font *f);

typedef struct { char family[96], style[64]; int weight; bool italic; } FontNames;
bool font_names(const Font *f, FontNames *out);
bool font_is_symbols(const Font *f);             /* it has drawings where letters should be */
int font_glyph(const Font *f, u32 cp);          /* 0 when the font does not have it */
float font_scale(const Font *f, float px);      /* font units to pixels */
int font_ascent(const Font *f);                 /* font units */
int font_descent(const Font *f);                /* negative */
int font_gap(const Font *f);                    /* to be added between lines */
int font_standing(const Font *f, int glyph);    /* how it is in a column; 0: the font has nothing else */
int font_units(const Font *f);                  /* in one size */
int font_advance(const Font *f, int glyph);
int font_kern(const Font *f, int left, int right);
/* Outline in font units, y up. False when there is nothing to draw. */
bool font_outline(const Font *f, int glyph, Path *out, float box[4]);

#endif
