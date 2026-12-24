/* Baseline JPEG (ITU T.81). Every row of blocks begins anew (restart markers), so
   that bands can be written at the same time. */
#include "files/encoder.h"

static const u8 zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};
/* The tables of annex K, in the order of rows. */
static const u8 quant[2][64] = {
    { 16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
      18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99 },
    { 17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
      99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99 },
};
static const u8 dc_bits[2][16] = { { 0, 1, 5, 1, 1, 1, 1, 1, 1 }, { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1 } };
static const u8 dc_vals[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
static const u8 ac_bits[2][16] = { { 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7D }, { 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77 } };
static const u8 ac_vals[2][162] = {
    { 0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xA1, 0x08, 0x23, 0x42, 0xB1, 0xC1, 0x15, 0x52, 0xD1, 0xF0,
      0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0A, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
      0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
      0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4, 0xC5,
      0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8,
      0xF9, 0xFA },
    { 0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xA1, 0xB1, 0xC1, 0x09, 0x23, 0x33, 0x52, 0xF0,
      0x15, 0x62, 0x72, 0xD1, 0x0A, 0x16, 0x24, 0x34, 0xE1, 0x25, 0xF1, 0x17, 0x18, 0x19, 0x1A, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
      0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
      0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3,
      0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8,
      0xF9, 0xFA },
};

typedef struct { u16 code[256]; u8 len[256]; } Huff;
typedef struct {
    u8 q[2][64];                /* by rows */
    float scale[2][64];
    float cosine[8][8];
    Huff dc[2], ac[2];
    bool half;                  /* the two of colour at half the size */
    int unit;                   /* 8 or 16 */
} Jpeg;

static void huff(Huff *h, const u8 *bits, const u8 *vals)
{
    u32 code = 0;
    int k = 0;
    for (int l = 0; l < 16; l++, code <<= 1)
        for (int i = 0; i < bits[l]; i++) { h->code[vals[k]] = (u16)code++; h->len[vals[k++]] = (u8)(l + 1); }
}

static void segment(StrBuf *out, int marker, const StrBuf *b)
{
    put8(out, 0xFF);
    put8(out, marker);
    put_be16(out, (u32)b->n + 2);
    sb_add(out, b->s, b->n);
}

static void tables(StrBuf *out, int kind, const u8 *bits, const u8 *vals)
{
    int n = 0;
    StrBuf b = { 0 };
    for (int i = 0; i < 16; i++) n += bits[i];
    put8(&b, kind);
    sb_add(&b, (const char *)bits, 16);
    sb_add(&b, (const char *)vals, (size_t)n);
    segment(out, 0xC4, &b);
    sb_free(&b);
}

static void head(Image *im, StrBuf *out)
{
    Jpeg *j = im->own = mem_alloc(sizeof *j);
    int s = im->quality < 50 ? 5000 / im->quality : 200 - im->quality * 2, pairs = im->channels == 3 ? 2 : 1;
    for (int t = 0; t < 2; t++) {
        for (int i = 0; i < 64; i++) {
            j->q[t][i] = (u8)iclamp((quant[t][i] * s + 50) / 100, 1, 255);
            j->scale[t][i] = 1.f / j->q[t][i];
        }
        huff(&j->dc[t], dc_bits[t], dc_vals);
        huff(&j->ac[t], ac_bits[t], ac_vals[t]);
    }
    for (int u = 0; u < 8; u++) for (int x = 0; x < 8; x++) j->cosine[u][x] = (u ? .5f : .35355339f) * cosf((float)((2 * x + 1) * u) * IRO_PI / 16);
    j->half = im->channels == 3 && im->quality < 90;
    j->unit = j->half ? 16 : 8;

    StrBuf b = { 0 };
    sb_add(out, "\xFF\xD8", 2);
    if (!im->cmyk) {
        u32 dpi = (u32)iclamp((int)(im->dpi + .5), 1, 65535);
        sb_add(&b, "JFIF\0\1\1\1", 8);
        put_be16(&b, (u32)iclamp((int)(im->dpi_x + .5), 1, 65535));
        put_be16(&b, dpi);
        put_be16(&b, 0);
        segment(out, 0xE0, &b);
    } else {
        sb_add(&b, "Adobe\0\x64\0\0\0\0\0", 12);        /* inks, and turned over, as Adobe began to do */
        segment(out, 0xEE, &b);
        b.n = 0;                                        /* the resolution, which JFIF would say, in EXIF */
        sb_add(&b, "Exif\0\0II*\0\x08\0\0\0\3\0", 16);
        for (int i = 0; i < 2; i++) { put_le16(&b, 282 + (u32)i); put_le16(&b, 5); put_le32(&b, 1); put_le32(&b, 50); }
        put_le16(&b, 296); put_le16(&b, 3); put_le32(&b, 1); put_le32(&b, 2);
        put_le32(&b, 0);
        put_le32(&b, (u32)(im->dpi * 100 + .5));
        put_le32(&b, 100);
        segment(out, 0xE1, &b);
    }
    int parts = (int)((im->icc.n + 65518) / 65519);
    for (int i = 0; i < parts; i++) {
        size_t at = (size_t)i * 65519, n = im->icc.n - at;
        b.n = 0;
        sb_add(&b, "ICC_PROFILE", 12);
        put8(&b, i + 1);
        put8(&b, parts);
        sb_add(&b, im->icc.s + at, n < 65519 ? n : 65519);
        segment(out, 0xE2, &b);
    }
    for (int t = 0; t < pairs; t++) {
        b.n = 0;
        put8(&b, t);
        for (int i = 0; i < 64; i++) put8(&b, j->q[t][zigzag[i]]);
        segment(out, 0xDB, &b);
    }
    b.n = 0;
    put8(&b, 8);
    put_be16(&b, (u32)im->h);
    put_be16(&b, (u32)im->w);
    put8(&b, im->channels);
    for (int i = 0; i < im->channels; i++) { put8(&b, i + 1); put8(&b, !i && j->half ? 0x22 : 0x11); put8(&b, i && pairs == 2); }
    segment(out, 0xC0, &b);
    for (int t = 0; t < pairs; t++) { tables(out, t, dc_bits[t], dc_vals); tables(out, 16 | t, ac_bits[t], ac_vals[t]); }
    b.n = 0;
    put_be16(&b, (u32)((im->w + j->unit - 1) / j->unit));
    segment(out, 0xDD, &b);
    b.n = 0;
    put8(&b, im->channels);
    for (int i = 0; i < im->channels; i++) { put8(&b, i + 1); put8(&b, i && pairs == 2 ? 0x11 : 0); }
    put8(&b, 0);
    put8(&b, 63);
    put8(&b, 0);
    segment(out, 0xDA, &b);
    sb_free(&b);
}

typedef struct { StrBuf *out; u32 bits; int n; } Bits;

static void put(Bits *b, u32 v, int n)
{
    b->bits = b->bits << n | v;
    b->n += n;
    while (b->n >= 8) {
        int c = b->bits >> (b->n - 8) & 255;
        put8(b->out, c);
        if (c == 255) put8(b->out, 0);
        b->n -= 8;
    }
}

static void number(Bits *b, const Huff *h, int run, int v)
{
    int a = abs(v), n = 0;
    while (a >> n) n++;
    put(b, h->code[run << 4 | n], h->len[run << 4 | n]);
    if (n) put(b, (u32)(v < 0 ? v + (1 << n) - 1 : v), n);
}

static void block(Bits *b, const Jpeg *j, int t, const float in[64], int *last)
{
    float mid[64], v;
    int out[64], run = 0;
    for (int y = 0; y < 8; y++) for (int u = 0; u < 8; u++) {
        v = 0;
        for (int x = 0; x < 8; x++) v += in[y * 8 + x] * j->cosine[u][x];
        mid[y * 8 + u] = v;
    }
    for (int k = 0; k < 8; k++) for (int u = 0; u < 8; u++) {
        v = 0;
        for (int y = 0; y < 8; y++) v += mid[y * 8 + u] * j->cosine[k][y];
        v *= j->scale[t][k * 8 + u];
        out[k * 8 + u] = iclamp((int)(v < 0 ? v - .5f : v + .5f), k + u ? -1023 : -2047, k + u ? 1023 : 2047);
    }
    number(b, &j->dc[t], 0, out[0] - *last);
    *last = out[0];
    for (int i = 1; i < 64; i++) {
        int c = out[zigzag[i]];
        if (!c) { run++; continue; }
        for (; run > 15; run -= 16) put(b, j->ac[t].code[0xF0], j->ac[t].len[0xF0]);
        number(b, &j->ac[t], run, c);
        run = 0;
    }
    if (run) put(b, j->ac[t].code[0], j->ac[t].len[0]);
}

/* One value of a pixel, around zero; past the edges, that of the edge. */
static float value(const Image *im, const u8 *px, int rows, int x, int y, int c)
{
    const u8 *p = px + (size_t)imin(y, rows - 1) * (size_t)im->stride + (size_t)imin(x, im->w - 1) * (size_t)im->channels;
    if (im->channels != 3) return (float)(im->cmyk ? 255 - p[c] : p[c]) - 128;
    float r = p[0], g = p[1], b = p[2];
    return c == 0 ? .299f * r + .587f * g + .114f * b - 128 : c == 1 ? -.168736f * r - .331264f * g + .5f * b : .5f * r - .418688f * g - .081312f * b;
}

static void band(const Image *im, int i, const u8 *px, int rows, BandOut *out)
{
    const Jpeg *j = im->own;
    int unit = j->unit, across = (im->w + unit - 1) / unit, down = (rows + unit - 1) / unit;
    float v[64];
    for (int my = 0; my < down; my++) {
        Bits b = { &out->out, 0, 0 };
        int last[4] = { 0 }, number_ = i * (BAND / unit) + my;
        for (int mx = 0; mx < across; mx++) {
            int x0 = mx * unit, y0 = my * unit;
            for (int c = 0; c < im->channels; c++) {
                int t = im->channels == 3 && c, n = j->half && !c ? 4 : 1;
                bool small = j->half && c;
                for (int k = 0; k < n; k++) {
                    int bx = x0 + (k & 1) * 8, by = y0 + (k >> 1) * 8;
                    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
                        if (!small) { v[y * 8 + x] = value(im, px, rows, bx + x, by + y, c); continue; }
                        int sx = x0 + x * 2, sy = y0 + y * 2;
                        v[y * 8 + x] = (value(im, px, rows, sx, sy, c) + value(im, px, rows, sx + 1, sy, c) + value(im, px, rows, sx, sy + 1, c) + value(im, px, rows, sx + 1, sy + 1, c)) / 4;
                    }
                    block(&b, j, t, v, &last[c]);
                }
            }
        }
        if (b.n) put(&b, (1u << (8 - b.n)) - 1, 8 - b.n);
        if (i < im->bands - 1 || my < down - 1) { put8(&out->out, 0xFF); put8(&out->out, 0xD0 + (number_ & 7)); }
    }
}

static void tail(Image *im, u64 at, StrBuf *out) { (void)im; (void)at; sb_add(out, "\xFF\xD9", 2); }

const Encoder encoder_jpeg = { false, head, band, NULL, tail };
