/* Between picture.c, which finishes the pixels, and each format, which reads them. */
#ifndef IRO_FILES_DECODER_H
#define IRO_FILES_DECODER_H

#include "core/str.h"

typedef enum { RAW_COLOR, RAW_GREY, RAW_CMYK } RawKind;

typedef struct {
    int w, h;
    double dpi;
    RawKind kind;               /* GREY: like COLOR with the three the same, and a profile of one channel */
    u32 *px;                    /* COLOR: 0xAARRGGBB; CMYK: 0xKKYYMMCC, 255 is all the ink */
    bool alpha;                 /* some of it may be transparent */
    bool premultiplied;
    int turn;                   /* as in EXIF, 1 to 8; 0 = as it is */
    StrBuf icc;                 /* or empty */
} Raw;

/* False when it is not a picture they understand. What is cut short is left empty. */
typedef bool (*Decoder)(const u8 *p, size_t n, Raw *out);
bool decode_png(const u8 *p, size_t n, Raw *out);
bool decode_jpeg(const u8 *p, size_t n, Raw *out);
bool decode_tiff(const u8 *p, size_t n, Raw *out);
bool decode_bmp(const u8 *p, size_t n, Raw *out);
bool decode_gif(const u8 *p, size_t n, Raw *out);
bool decode_webp(const u8 *p, size_t n, Raw *out);
bool decode_jxl(const u8 *p, size_t n, Raw *out);

bool decode_dib(const u8 *p, size_t n, size_t pixels, Raw *out);        /* pixels: where they are, 0 = after the header */
/* A piece of a TIFF. tables: what goes before it. */
bool decode_jpeg_part(const u8 *tables, size_t tn, const u8 *p, size_t n, Raw *out, bool as_is);
int exif_turn(const u8 *p, size_t n);   /* p: the TIFF inside */

/* Room for the pixels, cleared; false when it is too big. */
bool raw_room(Raw *r, double w, double h);

static inline u32 get16b(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static inline u32 get32b(const u8 *p) { return get16b(p) << 16 | get16b(p + 2); }
static inline u32 get16l(const u8 *p) { return (u32)p[1] << 8 | p[0]; }
static inline u32 get32l(const u8 *p) { return get16l(p + 2) << 16 | get16l(p); }
static inline u32 argb(u32 a, u32 r, u32 g, u32 b) { return a << 24 | r << 16 | g << 8 | b; }
static inline u32 to8(u32 v) { return (v * 255 + 32767) / 65535; }      /* from 16 bits */

/* The codes of GIF (the lowest bit first) and of TIFF (the highest, and one code
   earlier). Returns how many bytes came out. */
size_t lzw_read(const u8 *p, size_t n, int bits, bool tiff, u8 *out, size_t cap);

#endif
