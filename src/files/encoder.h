/* Between export.c, which makes the pixels, and each format, which writes them.
   A picture is written in bands of 256 rows, several at a time. */
#ifndef IRO_FILES_ENCODER_H
#define IRO_FILES_ENCODER_H

#include "core/deflate.h"
#include "files/export.h"

#define BAND 256

typedef struct {
    int w, h, bands;
    int channels;               /* 1 to 4, of 8 bits; or 1 of 1 bit */
    bool bits;                  /* one bit per pixel: 1 is white */
    bool alpha;                 /* the last channel */
    bool cmyk;                  /* 0 is no ink */
    int stride;                 /* bytes in a row */
    int quality;
    double dpi, dpi_x;                  /* of the rows, and of the columns: not the same when pixels are not square */
    StrBuf icc;                 /* or empty */
    const char *icc_name;
    u32 at4;                    /* not 0: goes in the fourth byte of the file at the end */
    void *own;                  /* of the format */
} Image;

typedef struct { StrBuf out; u32 sum; size_t raw; } BandOut;    /* sum and raw: for formats that need them */

typedef struct {
    bool from_below;            /* the last band goes first */
    void (*head)(Image *im, StrBuf *out);
    /* From any thread. `rows` rows of `stride` bytes, in the order R G B A. */
    void (*band)(const Image *im, int i, const u8 *px, int rows, BandOut *out);
    void (*placed)(Image *im, int i, u64 at, const BandOut *b);     /* where it went; may be NULL */
    void (*tail)(Image *im, u64 at, StrBuf *out);
} Encoder;

extern const Encoder encoder_png, encoder_jpeg, encoder_tiff, encoder_bmp;

u32 export_divide(u32 c);       /* no longer premultiplied */
const char *export_svg(const Project *p, const Canvas *c, const ExportOptions *o, const char *path);      /* svg_out.c */

static inline void put8(StrBuf *b, int v) { char c = (char)v; sb_add(b, &c, 1); }
static inline void put_be16(StrBuf *b, u32 v) { put8(b, (int)(v >> 8)); put8(b, (int)v); }
static inline void put_be32(StrBuf *b, u32 v) { put_be16(b, v >> 16); put_be16(b, v & 0xFFFF); }
static inline void put_le16(StrBuf *b, u32 v) { put8(b, (int)v); put8(b, (int)(v >> 8)); }
static inline void put_le32(StrBuf *b, u32 v) { put_le16(b, v & 0xFFFF); put_le16(b, v >> 16); }

#endif
