#include "color/icc_read.h"
#include "color/print.h"
#include "color/space.h"
#include "jobs/jobs.h"

#define GRID 17
struct IccMap {
    int channels;
    float curve[3][256];                /* to light */
    float m[3][3];
    u8 (*inks)[4];                      /* GRID^4, of what is seen; K changes fastest */
};

typedef struct { const u8 *p; size_t n; } Part;
static u32 be16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 be32(const u8 *p) { return be16(p) << 16 | be16(p + 2); }
static double fixed(const u8 *p) { return (i32)be32(p) / 65536.0; }

static bool tag(const u8 *p, size_t n, const char *sig, Part *o)
{
    if (n < 132) return false;
    u32 count = be32(p + 128);
    for (u32 i = 0; i < count && i < 200 && 132 + (i + 1) * 12 <= n; i++) {
        const u8 *e = p + 132 + i * 12;
        u32 at = be32(e + 4), size = be32(e + 8);
        if (memcmp(e, sig, 4)) continue;
        if (at > n || size > n - at || size < 12) return false;
        *o = (Part){ p + at, size };
        return true;
    }
    return false;
}

static double table16(const u8 *p, int n, double x)
{
    x = fmin(1, fmax(0, x)) * (n - 1);
    int i = imin((int)x, n - 2);
    if (n < 2) return be16(p) / 65535.0;
    return (be16(p + i * 2) * (1 - (x - i)) + be16(p + i * 2 + 2) * (x - i)) / 65535.0;
}

static bool curve(Part t, double x, double *y)
{
    if (!memcmp(t.p, "curv", 4)) {
        u32 n = be32(t.p + 8);
        if (!n) { *y = x; return true; }
        if (n > 65536 || 12 + (size_t)n * 2 > t.n) return false;
        *y = n == 1 ? pow(x, be16(t.p + 12) / 256.0) : table16(t.p + 12, (int)n, x);
        return true;
    }
    if (memcmp(t.p, "para", 4)) return false;
    static const u8 count[5] = { 1, 3, 4, 5, 7 };
    u32 kind = be16(t.p + 8);
    double v[7] = { 0 };
    if (kind > 4 || 12 + (size_t)count[kind] * 4 > t.n) return false;
    for (int i = 0; i < count[kind]; i++) v[i] = fixed(t.p + 12 + i * 4);
    double g = v[0], a = v[1], b = v[2], c = v[3], d = v[4];
    switch (kind) {
    case 0: *y = pow(x, g); break;
    case 1: *y = a && x >= -b / a ? pow(a * x + b, g) : 0; break;
    case 2: *y = a && x >= -b / a ? pow(a * x + b, g) + c : c; break;
    case 3: *y = x >= d ? pow(a * x + b, g) : c * x; break;
    default: *y = x >= d ? pow(a * x + b, g) + v[5] : c * x + v[6];
    }
    return true;
}

static void clear_to_rgb(const double linear[3], u8 *out) { for (int i = 0; i < 3; i++) out[2 - i] = linear_to_srgb((float)linear[i]); }

/* ---- four inks: a table of what each mix looks like ---- */

typedef struct { const u8 *p; int in, out, grid, ni, no; bool wide, lab; const u8 *curves, *cube, *after; } Lut;

static double entry(const Lut *l, const u8 *t, int i) { return l->wide ? be16(t + i * 2) / 65535.0 : t[i] / 255.0; }

static double along(const Lut *l, const u8 *t, int n, double x)
{
    x = fmin(1, fmax(0, x)) * (n - 1);
    int i = imax(0, imin((int)x, n - 2));
    return entry(l, t, i) * (1 - (x - i)) + entry(l, t, i + 1) * (x - i);
}

static bool lut_open(Part t, bool lab, Lut *l)
{
    memset(l, 0, sizeof *l);
    if (t.n < 52) return false;
    l->wide = !memcmp(t.p, "mft2", 4);
    if (!l->wide && memcmp(t.p, "mft1", 4)) return false;
    l->in = t.p[8];
    l->out = t.p[9];
    l->grid = t.p[10];
    l->ni = l->wide ? (int)be16(t.p + 48) : 256;
    l->no = l->wide ? (int)be16(t.p + 50) : 256;
    l->lab = lab;
    if (l->in != 4 || l->out != 3 || l->grid < 2 || l->ni < 2 || l->no < 2) return false;
    size_t each = l->wide ? 2 : 1, cube = (size_t)l->grid * (size_t)l->grid * (size_t)l->grid * (size_t)l->grid * 3;
    l->curves = t.p + (l->wide ? 52 : 48);
    l->cube = l->curves + (size_t)l->ni * 4 * each;
    l->after = l->cube + cube * each;
    return (size_t)(l->after - t.p) + (size_t)l->no * 3 * each <= t.n;
}

static void lut_look(const Lut *l, const double ink[4], double rgb[3])
{
    size_t each = l->wide ? 2 : 1;
    int at[4];
    double f[4], v[3] = { 0 }, xyz[3];
    for (int i = 0; i < 4; i++) {
        double x = along(l, l->curves + (size_t)(i * l->ni) * each, l->ni, ink[i]) * (l->grid - 1);
        at[i] = imin((int)x, l->grid - 2);
        f[i] = x - at[i];
    }
    for (int c = 0; c < 16; c++) {
        double w = 1;
        int i = 0;
        for (int k = 0; k < 4; k++) { int up = c >> k & 1; w *= up ? f[k] : 1 - f[k]; i = i * l->grid + at[k] + up; }
        if (w > 0) for (int k = 0; k < 3; k++) v[k] += w * entry(l, l->cube, i * 3 + k);
    }
    for (int k = 0; k < 3; k++) v[k] = along(l, l->after + (size_t)(k * l->no) * each, l->no, v[k]);
    if (l->lab) {
        double s = l->wide ? 65535 / 65280.0 : 1, lab[3] = { v[0] * 100 * s, v[1] * 255 * s - 128, v[2] * 255 * s - 128 };
        lab_to_xyz(lab, xyz);
    } else for (int k = 0; k < 3; k++) xyz[k] = v[k] * (1 + 32767 / 32768.0);
    xyz_to_linear_srgb(xyz, rgb);
}

typedef struct { IccMap *m; const Lut *l; } Fill;

static void slab(int c, void *ctx)
{
    const Fill *f = ctx;
    for (int i = 0; i < GRID * GRID * GRID; i++) {
        double ink[4] = { c, i / (GRID * GRID), i / GRID % GRID, i % GRID }, rgb[3];
        u8 *o = f->m->inks[c * GRID * GRID * GRID + i];
        for (int k = 0; k < 4; k++) ink[k] /= GRID - 1;
        if (f->l) { lut_look(f->l, ink, rgb); clear_to_rgb(rgb, o); continue; }
        u32 v = print_to_rgb(PRINT_COATED, (float[4]){ (float)ink[0], (float)ink[1], (float)ink[2], (float)ink[3] });
        o[0] = (u8)v;
        o[1] = (u8)(v >> 8);
        o[2] = (u8)(v >> 16);
    }
}

static IccMap *inks(const Lut *l)
{
    IccMap *m = mem_alloc(sizeof *m);
    m->channels = 4;
    m->inks = mem_alloc(GRID * GRID * GRID * GRID * sizeof *m->inks);
    Fill f = { m, l };
    srgb_to_linear(0);
    jobs_for(GRID, slab, &f);
    return m;
}

IccMap *icc_inks(void) { return inks(NULL); }

/* ---- opening ---- */

IccMap *icc_open(const void *data, size_t n, int channels)
{
    static const char *const curves[3] = { "rTRC", "gTRC", "bTRC" }, *const colors[3] = { "rXYZ", "gXYZ", "bXYZ" };
    const u8 *p = data;
    Part t;
    if (n < 132 || memcmp(p + 36, "acsp", 4)) return NULL;
    const char *space = channels == 4 ? "CMYK" : channels == 1 ? "GRAY" : "RGB ";
    bool grey = !memcmp(p + 16, "GRAY", 4);
    if (memcmp(p + 16, space, 4) && !(channels == 1 && !memcmp(p + 16, "RGB ", 4))) return NULL;
    if (channels == 4) {
        Lut l;
        bool lab = !memcmp(p + 20, "Lab ", 4);
        if ((!tag(p, n, "A2B0", &t) || !lut_open(t, lab, &l)) && (!tag(p, n, "A2B1", &t) || !lut_open(t, lab, &l))) return NULL;
        return inks(&l);
    }
    IccMap *m = mem_alloc(sizeof *m);
    m->channels = channels;
    bool ok = true;
    for (int i = 0; i < 3 && ok; i++) {
        double y = 0, xyz[3], rgb[3];
        ok = tag(p, n, grey ? "kTRC" : curves[i], &t);
        for (int v = 0; v < 256 && ok; v++) { ok = curve(t, v / 255.0, &y); m->curve[i][v] = (float)y; }
        if (grey) { m->m[i][i] = 1; continue; }
        if (!ok || !(ok = tag(p, n, colors[i], &t) && t.n >= 20)) break;
        for (int k = 0; k < 3; k++) xyz[k] = fixed(t.p + 8 + k * 4);
        xyz_to_linear_srgb(xyz, rgb);
        for (int k = 0; k < 3; k++) m->m[i][k] = (float)rgb[k];
    }
    /* most of them are sRGB with another name */
    int most = 0;
    for (int i = 0; i < 512 && ok; i++) {
        u32 v = i < 256 ? (u32)i * 0x10101u : (u32)(i & 7) * 36 << 16 | (u32)(i >> 3 & 7) * 36 << 8 | (u32)(i >> 6 & 7) * 36, o = v;
        icc_apply(m, &o, 1);
        for (int k = 0; k < 24; k += 8) most = imax(most, abs((int)(v >> k & 255) - (int)(o >> k & 255)));
    }
    if (ok && most > 1) return m;
    icc_close(m);
    return NULL;
}

void icc_close(IccMap *m)
{
    if (m) mem_free(m->inks);
    mem_free(m);
}

void icc_apply(const IccMap *m, u32 *px, int n)
{
    if (m->channels == 4) {
        const int step[4] = { GRID * GRID * GRID, GRID * GRID, GRID, 1 };
        u32 was = ~px[0], now = 0;
        for (int i = 0; i < n; i++) {
            if (px[i] == was) { px[i] = now; continue; }
            was = px[i];
            int f[4], at = 0;
            for (int k = 0; k < 4; k++) { int v = (int)(was >> 8 * k & 255) * (GRID - 1), g = imin(v / 255, GRID - 2); f[k] = v - g * 255; at += g * step[k]; }
            float o[3] = { 0 };
            for (int c = 0; c < 16; c++) {
                float w = 1;
                int j = at;
                for (int k = 0; k < 4; k++) { int up = c >> k & 1; w *= (float)(up ? f[k] : 255 - f[k]) / 255; j += up * step[k]; }
                if (w > 0) for (int k = 0; k < 3; k++) o[k] += w * m->inks[j][k];
            }
            px[i] = now = 0xFF000000u | (u32)(o[2] + .5f) << 16 | (u32)(o[1] + .5f) << 8 | (u32)(o[0] + .5f);
        }
        return;
    }
    u32 was = 0, now = 0;
    bool any = false;
    for (int i = 0; i < n; i++) {
        u32 c = px[i] & 0xFFFFFF;
        if (!any || c != was) {
            float r = m->curve[0][c >> 16], g = m->curve[1][c >> 8 & 255], b = m->curve[2][c & 255];
            was = c;
            any = true;
            now = 0;
            for (int k = 0; k < 3; k++) now |= (u32)linear_to_srgb(r * m->m[0][k] + g * m->m[1][k] + b * m->m[2][k]) << (16 - 8 * k);
        }
        px[i] = (px[i] & 0xFF000000u) | now;
    }
}
