#include "color/space.h"

/* Adapted to D50 by the Bradford method, as profiles want them. */
const double rgb_to_xyz[RGB_COUNT][3][3] = {
    { { .4360747, .2225045, .0139322 }, { .3850649, .7168786, .0971045 }, { .1430804, .0606169, .7141733 } },
    { { .5151187, .2411892, -.0010505 }, { .2919778, .6922441, .0418782 }, { .1571035, .0665668, .7840713 } },
    { { .6097559, .3111242, .0194811 }, { .2052401, .6256560, .0608902 }, { .1492240, .0632197, .7448387 } },
};

static const double white[3] = { .9642, 1, .8249 };

double rgb_curve(RgbSpace s, double v)
{
    if (s == RGB_ADOBE) return pow(v, 563.0 / 256);
    return v <= .04045 ? v / 12.92 : pow((v + .055) / 1.055, 2.4);
}

double rgb_uncurve(RgbSpace s, double v)
{
    if (v <= 0) return 0;
    if (v >= 1) return 1;
    if (s == RGB_ADOBE) return pow(v, 256.0 / 563);
    return v <= .0031308 ? v * 12.92 : 1.055 * pow(v, 1 / 2.4) - .055;
}

/* Tables are filled the first time; two threads doing it write the same. */
static float light[256];
static u8 dark[4097];
static volatile bool ready;

static void fill(void)
{
    for (int i = 0; i < 4097; i++) dark[i] = (u8)(rgb_uncurve(RGB_SRGB, i / 4096.0) * 255 + .5);
    for (int i = 0; i < 256; i++) light[i] = (float)rgb_curve(RGB_SRGB, i / 255.0);
    ready = true;
}

float srgb_to_linear(u8 v) { if (!ready) fill(); return light[v]; }

u8 linear_to_srgb(float v)
{
    if (!ready) fill();
    v = fclamp(v, 0, 1);
    /* near black the curve is too steep for the table */
    if (v < .01f) return (u8)(rgb_uncurve(RGB_SRGB, v) * 255 + .5);
    return dark[(int)(v * 4096 + .5f)];
}

static void invert(const double m[3][3], double o[3][3])
{
    double d = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, e = (i + 2) % 3;
            o[i][j] = (m[a][c] * m[b][e] - m[a][e] * m[b][c]) / d;
        }
}

static void times(const double v[3], const double m[3][3], double o[3])
{
    double t[3];
    for (int j = 0; j < 3; j++) t[j] = v[0] * m[0][j] + v[1] * m[1][j] + v[2] * m[2][j];
    memcpy(o, t, sizeof t);
}

void linear_srgb_to_xyz(const double rgb[3], double xyz[3]) { times(rgb, rgb_to_xyz[RGB_SRGB], xyz); }

void xyz_to_linear_srgb(const double xyz[3], double rgb[3])
{
    double inv[3][3];
    invert(rgb_to_xyz[RGB_SRGB], inv);
    times(xyz, (const double (*)[3])inv, rgb);
}

void rgb_convert(u32 *px, int n, RgbSpace to)
{
    if (to == RGB_SRGB) return;
    double inv[3][3], m[3][3];
    u8 back[4097];
    invert(rgb_to_xyz[to], inv);
    for (int i = 0; i < 3; i++) times(rgb_to_xyz[RGB_SRGB][i], (const double (*)[3])inv, m[i]);
    for (int i = 0; i < 4097; i++) back[i] = (u8)(rgb_uncurve(to, i / 4096.0) * 255 + .5);
    for (int i = 0; i < n; i++) {
        u32 c = px[i], o = c & 0xFF000000u;
        float r = srgb_to_linear((u8)(c >> 16)), g = srgb_to_linear((u8)(c >> 8)), b = srgb_to_linear((u8)c);
        for (int j = 0; j < 3; j++) {
            double v = r * m[0][j] + g * m[1][j] + b * m[2][j];
            v = v < 0 ? 0 : v > 1 ? 1 : v;
            o |= (u32)(v < .01 ? (u8)(rgb_uncurve(to, v) * 255 + .5) : back[(int)(v * 4096 + .5)]) << (16 - 8 * j);
        }
        px[i] = o;
    }
}

static double lab_f(double t) { return t > 216.0 / 24389 ? cbrt(t) : (24389.0 / 27 * t + 16) / 116; }
static double lab_g(double t) { return t > 6.0 / 29 ? t * t * t : (116 * t - 16) * 27 / 24389; }

void xyz_to_lab(const double x[3], double lab[3])
{
    double a = lab_f(x[0] / white[0]), b = lab_f(x[1]), c = lab_f(x[2] / white[2]);
    lab[0] = 116 * b - 16;
    lab[1] = 500 * (a - b);
    lab[2] = 200 * (b - c);
}

void lab_to_xyz(const double lab[3], double x[3])
{
    double b = (lab[0] + 16) / 116;
    x[0] = lab_g(b + lab[1] / 500) * white[0];
    x[1] = lab_g(b);
    x[2] = lab_g(b - lab[2] / 200) * white[2];
}
