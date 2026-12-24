/* BMP: rows from the bottom up, blue first. */
#include "files/encoder.h"

static int line(const Image *im) { return ((im->channels == 1 && !im->bits ? im->w : im->bits ? im->stride : im->w * im->channels) + 3) & ~3; }

static void head(Image *im, StrBuf *out)
{
    int colors = im->bits ? 2 : im->channels == 1 ? 256 : 0, info = im->alpha ? 108 : 40;
    u32 meter = (u32)(im->dpi / .0254 + .5), meter_x = (u32)(im->dpi_x / .0254 + .5), start = (u32)(14 + info + colors * 4);
    u64 size = (u64)line(im) * (u64)im->h;
    sb_add(out, "BM", 2);
    put_le32(out, (u32)(size + start));
    put_le32(out, 0);
    put_le32(out, start);
    put_le32(out, (u32)info);
    put_le32(out, (u32)im->w);
    put_le32(out, (u32)im->h);
    put_le16(out, 1);
    put_le16(out, im->bits ? 1 : 8u * (u32)im->channels);
    put_le32(out, im->alpha ? 3 : 0);
    put_le32(out, (u32)size);
    put_le32(out, meter_x);
    put_le32(out, meter);
    put_le32(out, (u32)colors);
    put_le32(out, 0);
    if (im->alpha) {
        static const u32 masks[4] = { 0xFF0000, 0xFF00, 0xFF, 0xFF000000 };
        for (int i = 0; i < 4; i++) put_le32(out, masks[i]);
        put_le32(out, 0x73524742);          /* sRGB */
        for (int i = 0; i < 12; i++) put_le32(out, 0);
    }
    for (int i = 0; i < colors; i++) put_le32(out, (u32)(im->bits ? i * 255 : i) * 0x10101u);
}

static void band(const Image *im, int i, const u8 *px, int rows, BandOut *out)
{
    (void)i;
    size_t n = (size_t)line(im);
    u8 *b = mem_alloc(n);
    for (int y = rows - 1; y >= 0; y--) {
        const u8 *p = px + (size_t)y * (size_t)im->stride;
        if (im->channels < 3) memcpy(b, p, (size_t)im->stride);
        else for (int x = 0; x < im->w; x++) {
            u8 *o = b + x * im->channels;
            const u8 *q = p + x * im->channels;
            o[0] = q[2]; o[1] = q[1]; o[2] = q[0];
            if (im->alpha) o[3] = q[3];
        }
        sb_add(&out->out, (const char *)b, n);
    }
    mem_free(b);
}

static void tail(Image *im, u64 at, StrBuf *out) { (void)im; (void)at; (void)out; }

const Encoder encoder_bmp = { true, head, band, NULL, tail };
