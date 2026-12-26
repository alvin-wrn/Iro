/* A font as its files see it: what font.c, cff.c, kern.c and names.c share. */
#ifndef IRO_GFX_FONT_DATA_H
#define IRO_GFX_FONT_DATA_H

#include "gfx/font.h"

struct Font {
    const u8 *d;
    size_t n;
    bool mapped;                        /* the bytes are its own */
    u32 glyf, loca, hmtx, cmap, kern;   /* offsets; 0 = missing */
    u32 name, os2;
    int cmap_format, kern_pairs;
    bool symbol;                        /* its letters are at 0xF000 and on */
    int units, glyphs, hmetrics, ascent, descent, gap;
    bool long_loca;
    /* PostScript outlines */
    u32 cff, chars, gsubrs, subrs, fd_array, fd_select;
    /* the pairs of GPOS */
    u32 pairs[16];
    int npairs;
    /* those of GSUB that change a letter in a column */
    u32 stand[8];
    int nstand;
};

/* Reading outside the file gives zeros, so a broken font draws wrong, not worse. */
static inline u32 r8(const Font *f, size_t o) { return o < f->n ? f->d[o] : 0; }
static inline u32 r16(const Font *f, size_t o) { return o + 2 <= f->n ? (u32)f->d[o] << 8 | f->d[o + 1] : 0; }
static inline int s16(const Font *f, size_t o) { return (i16)(u16)r16(f, o); }
static inline u32 r32(const Font *f, size_t o) { return r16(f, o) << 16 | r16(f, o + 2); }

bool cff_open(Font *f);
void cff_outline(const Font *f, int glyph, Path *out);
void kern_open(Font *f, u32 gpos);
int font_cover(const Font *f, u32 at, int glyph);          /* its place in that coverage, or -1 */
void stand_open(Font *f, u32 gsub);
int kern_pair(const Font *f, int left, int right);

#endif
