#include "color/icc.h"

typedef struct { char sig[5]; u32 at, size; } Tag;
typedef struct { StrBuf body; Tag tag[20]; int n; } Icc;

static void w8(StrBuf *b, int v) { char c = (char)v; sb_add(b, &c, 1); }
static void w16(StrBuf *b, u32 v) { w8(b, (int)(v >> 8)); w8(b, (int)v); }
static void w32(StrBuf *b, u32 v) { w16(b, v >> 16); w16(b, v & 0xFFFF); }
static void fixed(StrBuf *b, double v) { w32(b, (u32)(i32)floor(v * 65536 + .5)); }

static void begin(Icc *p, const char *sig)
{
    while (p->body.n & 3) w8(&p->body, 0);
    memcpy(p->tag[p->n].sig, sig, 5);
    p->tag[p->n].at = (u32)p->body.n;
}
static void end(Icc *p) { p->tag[p->n].size = (u32)p->body.n - p->tag[p->n].at; p->n++; }
static void again(Icc *p, const char *sig) { p->tag[p->n] = p->tag[p->n - 1]; memcpy(p->tag[p->n++].sig, sig, 5); }

static void xyz(Icc *p, const char *sig, double x, double y, double z)
{
    begin(p, sig);
    sb_add(&p->body, "XYZ \0\0\0\0", 8);
    fixed(&p->body, x);
    fixed(&p->body, y);
    fixed(&p->body, z);
    end(p);
}

static void words(Icc *p, const char *name)
{
    StrBuf *b = &p->body;
    u32 n = (u32)strlen(name) + 1;
    begin(p, "desc");
    sb_add(b, "desc\0\0\0\0", 8);
    w32(b, n);
    sb_add(b, name, n);
    w32(b, 0);
    w32(b, 0);
    w16(b, 0);
    w8(b, 0);
    for (int i = 0; i < 67; i++) w8(b, 0);
    end(p);
    begin(p, "cprt");
    static const char free_[] = "No copyright, use freely";
    sb_add(b, "text\0\0\0\0", 8);
    sb_add(b, free_, sizeof free_);
    end(p);
    xyz(p, "wtpt", .9642, 1, .8249);
}

static void curve(Icc *p, const char *sig, RgbSpace s)
{
    StrBuf *b = &p->body;
    begin(p, sig);
    sb_add(b, "curv\0\0\0\0", 8);
    if (s == RGB_ADOBE) { w32(b, 1); w16(b, 563); }     /* 2.19921875 */
    else {
        w32(b, 1024);
        for (int i = 0; i < 1024; i++) w16(b, (u32)(rgb_curve(s, i / 1023.0) * 65535 + .5));
    }
    end(p);
}

static void finish(Icc *p, StrBuf *out, const char *cls, const char *space, const char *pcs, int intent)
{
    size_t start = out->n;
    u32 head = 128 + 4 + 12 * (u32)p->n;
    while (p->body.n & 3) w8(&p->body, 0);
    w32(out, head + (u32)p->body.n);
    w32(out, 0);
    w32(out, 0x02400000);
    sb_add(out, cls, 4);
    sb_add(out, space, 4);
    sb_add(out, pcs, 4);
    static const u16 date[6] = { 2026, 1, 1, 0, 0, 0 };
    for (int i = 0; i < 6; i++) w16(out, date[i]);
    sb_add(out, "acspMSFT", 8);
    for (int i = 0; i < 5; i++) w32(out, 0);
    w32(out, (u32)intent);
    fixed(out, .9642);
    fixed(out, 1);
    fixed(out, .8249);
    while (out->n - start < 128) w8(out, 0);
    w32(out, (u32)p->n);
    for (int i = 0; i < p->n; i++) {
        sb_add(out, p->tag[i].sig, 4);
        w32(out, head + p->tag[i].at);
        w32(out, p->tag[i].size);
    }
    sb_add(out, p->body.s, p->body.n);
    sb_free(&p->body);
}

const char *icc_rgb_name(RgbSpace s)
{
    static const char *const names[RGB_COUNT] = { "sRGB IEC61966-2.1", "Display P3", "Compatible with Adobe RGB (1998)" };
    return names[s];
}

void icc_rgb(StrBuf *out, RgbSpace s)
{
    static const char *const cols[3] = { "rXYZ", "gXYZ", "bXYZ" };
    Icc p = { 0 };
    words(&p, icc_rgb_name(s));
    for (int i = 0; i < 3; i++) xyz(&p, cols[i], rgb_to_xyz[s][i][0], rgb_to_xyz[s][i][1], rgb_to_xyz[s][i][2]);
    curve(&p, "rTRC", s);
    again(&p, "gTRC");
    again(&p, "bTRC");
    finish(&p, out, "mntr", "RGB ", "XYZ ", 0);
}

void icc_grey(StrBuf *out)
{
    Icc p = { 0 };
    words(&p, "Gray with the sRGB curve");
    curve(&p, "kTRC", RGB_SRGB);
    finish(&p, out, "mntr", "GRAY", "XYZ ", 0);
}

/* The head of a "lut16Type": straight curves on both ends of the grid. */
static void lut_head(StrBuf *b, int in_, int out, int grid)
{
    sb_add(b, "mft2\0\0\0\0", 8);
    w8(b, in_);
    w8(b, out);
    w8(b, grid);
    w8(b, 0);
    for (int i = 0; i < 9; i++) w32(b, i % 4 ? 0 : 65536);
    w16(b, 2);
    w16(b, 2);
    for (int i = 0; i < in_; i++) { w16(b, 0); w16(b, 65535); }
}
static void lut_tail(StrBuf *b, int out) { for (int i = 0; i < out; i++) { w16(b, 0); w16(b, 65535); } }

#define FROM 11                 /* points of the grid from inks to Lab */
#define TO 25                   /* and from Lab to inks */

void icc_print(StrBuf *out, Print pr)
{
    static const char *const names[PRINT_COUNT] = { "Iro Coated (like FOGRA39)", "Iro Web Coated (like SWOP)" };
    Icc p = { 0 };
    StrBuf *b = &p.body;
    print_prepare(pr);
    words(&p, names[pr]);
    begin(&p, "A2B0");
    lut_head(b, 4, 3, FROM);
    for (int i = 0; i < FROM * FROM * FROM * FROM; i++) {
        float ink[4] = { (float)(i / (FROM * FROM * FROM)) / (FROM - 1), (float)(i / (FROM * FROM) % FROM) / (FROM - 1), (float)(i / FROM % FROM) / (FROM - 1), (float)(i % FROM) / (FROM - 1) }, v[3];
        double rgb[3], x[3], lab[3];
        print_to_linear(pr, ink, v);
        for (int k = 0; k < 3; k++) rgb[k] = v[k];
        linear_srgb_to_xyz(rgb, x);
        xyz_to_lab(x, lab);
        w16(b, (u32)(fclamp((float)lab[0] / 100, 0, 1) * 65280 + .5f));
        w16(b, (u32)(fclamp((float)lab[1] + 128, 0, 255) * 256 + .5f));
        w16(b, (u32)(fclamp((float)lab[2] + 128, 0, 255) * 256 + .5f));
    }
    lut_tail(b, 3);
    end(&p);
    again(&p, "A2B1");
    again(&p, "A2B2");
    begin(&p, "B2A0");
    lut_head(b, 3, 4, TO);
    for (int i = 0; i < TO * TO * TO; i++) {
        double step = 65535.0 / (TO - 1), lab[3] = { i / (TO * TO) * step / 652.8, i / TO % TO * step / 256 - 128, i % TO * step / 256 - 128 }, x[3], rgb[3];
        u32 c = 0;
        u8 ink[4];
        if (lab[0] > 100) lab[0] = 100;
        lab_to_xyz(lab, x);
        xyz_to_linear_srgb(x, rgb);
        for (int k = 0; k < 3; k++) c = c << 8 | linear_to_srgb((float)rgb[k]);
        print_from_rgb(pr, c, ink);
        for (int k = 0; k < 4; k++) w16(b, ink[k] * 257u);
    }
    lut_tail(b, 4);
    end(&p);
    again(&p, "B2A1");
    again(&p, "B2A2");
    begin(&p, "gamt");          /* everything is said to fit: Iro has fitted it before */
    lut_head(b, 3, 1, 2);
    for (int i = 0; i < 8; i++) w16(b, 0);
    lut_tail(b, 1);
    end(&p);
    finish(&p, out, "prtr", "CMYK", "Lab ", 1);
}
