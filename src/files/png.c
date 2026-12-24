/* PNG (ISO/IEC 15948). Each band is a chunk of its own. */
#include "files/encoder.h"

static void chunk(StrBuf *out, const char *name, const void *data, size_t n)
{
    put_be32(out, (u32)n);
    sb_add(out, name, 4);
    sb_add(out, data, n);
    put_be32(out, crc32_add(crc32_add(0, name, 4), data, n));
}

static void head(Image *im, StrBuf *out)
{
    StrBuf b = { 0 };
    im->own = mem_alloc(sizeof(u32));
    *(u32 *)im->own = 1;
    sb_add(out, "\x89PNG\r\n\x1a\n", 8);
    put_be32(&b, (u32)im->w);
    put_be32(&b, (u32)im->h);
    put8(&b, im->bits ? 1 : 8);
    put8(&b, (im->channels > 2 ? 2 : 0) + (im->alpha ? 4 : 0));
    put8(&b, 0);
    put8(&b, 0);
    put8(&b, 0);
    chunk(out, "IHDR", b.s, b.n);
    if (im->icc.n) {
        b.n = 0;
        sb_add(&b, im->icc_name, strlen(im->icc_name) + 1);
        put8(&b, 0);
        sb_add(&b, "\x78\x9C", 2);
        deflate_piece(&b, im->icc.s, im->icc.n, true);
        put_be32(&b, adler32(im->icc.s, im->icc.n));
        chunk(out, "iCCP", b.s, b.n);
    }
    b.n = 0;
    u32 meter = (u32)(im->dpi / .0254 + .5), meter_x = (u32)(im->dpi_x / .0254 + .5);
    put_be32(&b, meter_x);
    put_be32(&b, meter);
    put8(&b, 1);
    chunk(out, "pHYs", b.s, b.n);
    chunk(out, "IDAT", "\x78\x9C", 2);
    sb_free(&b);
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, x = abs(p - a), y = abs(p - b), z = abs(p - c);
    return x <= y && x <= z ? a : y <= z ? b : c;
}

/* The filter whose result is nearest to zero is the one that will compress best. */
static void filter(const u8 *row, const u8 *up, int n, int bpp, u8 *out, u8 *tmp)
{
    u32 best = ~0u;
    for (int f = 0; f < 5; f++) {
        if (!up && f > 1) break;
        u32 sum = 0;
        for (int i = 0; i < n; i++) {
            int a = i >= bpp ? row[i - bpp] : 0, b = up ? up[i] : 0, c = up && i >= bpp ? up[i - bpp] : 0;
            u8 v = (u8)(row[i] - (f == 0 ? 0 : f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : paeth(a, b, c)));
            tmp[i] = v;
            sum += v < 128 ? v : 256u - v;
        }
        if (sum >= best) continue;
        best = sum;
        out[0] = (u8)f;
        memcpy(out + 1, tmp, (size_t)n);
    }
}

static void band(const Image *im, int i, const u8 *px, int rows, BandOut *out)
{
    size_t row = (size_t)im->stride + 1;
    u8 *raw = mem_alloc(row * (size_t)rows), *tmp = mem_alloc((size_t)im->stride);
    for (int y = 0; y < rows; y++) {
        const u8 *p = px + (size_t)y * (size_t)im->stride;
        u8 *o = raw + row * (size_t)y;
        if (im->bits) memcpy(o + 1, p, (size_t)im->stride);
        else filter(p, y ? p - im->stride : NULL, im->stride, im->channels, o, tmp);
    }
    StrBuf z = { 0 };
    deflate_piece(&z, raw, row * (size_t)rows, i == im->bands - 1);
    out->sum = adler32(raw, row * (size_t)rows);
    out->raw = row * (size_t)rows;
    chunk(&out->out, "IDAT", z.s, z.n);
    sb_free(&z);
    mem_free(raw);
    mem_free(tmp);
}

static void placed(Image *im, int i, u64 at, const BandOut *b)
{
    (void)i; (void)at;
    u32 *sum = im->own;
    *sum = adler32_join(*sum, b->sum, b->raw);
}

static void tail(Image *im, u64 at, StrBuf *out)
{
    (void)at;
    u32 s = *(u32 *)im->own;
    const u8 b[4] = { (u8)(s >> 24), (u8)(s >> 16), (u8)(s >> 8), (u8)s };
    chunk(out, "IDAT", b, 4);
    chunk(out, "IEND", "", 0);
}

const Encoder encoder_png = { false, head, band, placed, tail };
