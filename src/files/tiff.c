/* TIFF 6.0: strips compressed with DEFLATE, and the directory at the end. */
#include "files/encoder.h"

typedef struct { u32 at, size; } Strip;
typedef enum { T_ASCII = 2, T_SHORT = 3, T_LONG = 4, T_RATIO = 5, T_BYTES = 7 } Type;

static void head(Image *im, StrBuf *out)
{
    im->own = mem_alloc((size_t)im->bands * sizeof(Strip));
    sb_add(out, "II*\0\0\0\0\0", 8);
}

static void band(const Image *im, int i, const u8 *px, int rows, BandOut *out)
{
    (void)i;
    size_t n = (size_t)im->stride * (size_t)rows;
    u8 *raw = mem_alloc(n);
    memcpy(raw, px, n);
    if (!im->bits)
        for (int y = 0; y < rows; y++) {
            u8 *p = raw + (size_t)y * (size_t)im->stride;
            for (int x = im->stride - 1; x >= im->channels; x--) p[x] = (u8)(p[x] - p[x - im->channels]);
        }
    sb_add(&out->out, "\x78\x9C", 2);
    deflate_piece(&out->out, raw, n, true);
    put_be32(&out->out, adler32(raw, n));
    mem_free(raw);
}

static void placed(Image *im, int i, u64 at, const BandOut *b)
{
    ((Strip *)im->own)[i] = (Strip){ (u32)at, (u32)b->out.n };
}

/* An entry of the directory: what does not fit in four bytes goes before it. */
static void entry(StrBuf *dir, StrBuf *data, u32 base, int tag, Type type, u32 count, const StrBuf *v)
{
    put_le16(dir, (u32)tag);
    put_le16(dir, (u32)type);
    put_le32(dir, count);
    if (v->n <= 4) { sb_add(dir, v->s, v->n); for (size_t i = v->n; i < 4; i++) put8(dir, 0); return; }
    if (data->n & 1) put8(data, 0);
    put_le32(dir, base + (u32)data->n);
    sb_add(data, v->s, v->n);
}

static void tail(Image *im, u64 at, StrBuf *out)
{
    const Strip *s = im->own;
    StrBuf dir = { 0 }, data = { 0 }, v = { 0 };
    int n = 0, res = (int)(im->dpi * 100 + .5), res_x = (int)(im->dpi_x * 100 + .5);
    u32 base = (u32)at;
    if (base & 1) { put8(out, 0); base++; }
#define ENTRY(tag, type, count, ...) do { v.n = 0; __VA_ARGS__; entry(&dir, &data, base, tag, type, (u32)(count), &v); n++; } while (0)
    ENTRY(256, T_LONG, 1, put_le32(&v, (u32)im->w));
    ENTRY(257, T_LONG, 1, put_le32(&v, (u32)im->h));
    ENTRY(258, T_SHORT, im->channels, for (int i = 0; i < im->channels; i++) put_le16(&v, im->bits ? 1 : 8));
    ENTRY(259, T_SHORT, 1, put_le16(&v, 8));
    ENTRY(262, T_SHORT, 1, put_le16(&v, im->cmyk ? 5 : im->channels < 3 ? 1 : 2));
    ENTRY(273, T_LONG, im->bands, for (int i = 0; i < im->bands; i++) put_le32(&v, s[i].at));
    ENTRY(277, T_SHORT, 1, put_le16(&v, (u32)im->channels));
    ENTRY(278, T_LONG, 1, put_le32(&v, BAND));
    ENTRY(279, T_LONG, im->bands, for (int i = 0; i < im->bands; i++) put_le32(&v, s[i].size));
    ENTRY(282, T_RATIO, 1, put_le32(&v, (u32)res_x); put_le32(&v, 100));
    ENTRY(283, T_RATIO, 1, put_le32(&v, (u32)res); put_le32(&v, 100));
    ENTRY(296, T_SHORT, 1, put_le16(&v, 2));
    ENTRY(305, T_ASCII, 4, sb_add(&v, "Iro", 4));
    if (!im->bits) ENTRY(317, T_SHORT, 1, put_le16(&v, 2));
    if (im->cmyk) ENTRY(332, T_SHORT, 1, put_le16(&v, 1));
    if (im->alpha) ENTRY(338, T_SHORT, 1, put_le16(&v, 2));
    if (im->icc.n) ENTRY(34675, T_BYTES, im->icc.n, sb_add(&v, im->icc.s, im->icc.n));
#undef ENTRY
    if (data.n & 1) put8(&data, 0);
    if (data.n) sb_add(out, data.s, data.n);
    im->at4 = base + (u32)data.n;
    put_le16(out, (u32)n);
    sb_add(out, dir.s, dir.n);
    put_le32(out, 0);
    sb_free(&dir);
    sb_free(&data);
    sb_free(&v);
}

const Encoder encoder_tiff = { false, head, band, placed, tail };
