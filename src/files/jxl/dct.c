#include "files/jxl/frame.h"

#define LANES 8
static float part[9][128];              /* 1 / 2cos: by the logarithm of the size */
static volatile bool ready;

void dct_start(void)
{
    if (ready) return;
    for (int k = 2; k < 9; k++) for (int i = 0; i < 1 << (k - 1); i++) part[k][i] = (float)(.5 / cos(3.14159265358979323846 * (2 * i + 1) / (2 << k)));
    ready = true;
}

/* Several columns at once. The first number is the mean; t is as big as v. */
static void back(float (*v)[LANES], int log, float (*t)[LANES])
{
    int n = 1 << log, half = n / 2;
    if (!log) return;
    if (log == 1) { for (int l = 0; l < LANES; l++) { float a = v[0][l], b = v[1][l]; v[0][l] = a + b; v[1][l] = a - b; } return; }
    for (int i = 0; i < half; i++) for (int l = 0; l < LANES; l++) t[i][l] = v[2 * i][l];
    for (int l = 0; l < LANES; l++) t[half][l] = v[1][l] * 1.41421356237f;
    for (int i = 1; i < half; i++) for (int l = 0; l < LANES; l++) t[half + i][l] = v[2 * i - 1][l] + v[2 * i + 1][l];
    back(t, log - 1, v);
    back(t + half, log - 1, v);
    for (int i = 0; i < half; i++) {
        float m = part[log][i];
        for (int l = 0; l < LANES; l++) { float a = t[i][l], b = t[half + i][l] * m; v[i][l] = a + b; v[n - 1 - i][l] = a - b; }
    }
}

/* Those that are not wider than tall come lying down. */
void dct_back(const float *in, int r, int c, float *out, int stride, float *t)
{
    float v[256][LANES], w[256][LANES];
    int lr = log2_down((u32)r), lc = log2_down((u32)c);
    for (int u = 0; u < c; u += LANES) {
        int n = imin(LANES, c - u);
        for (int y = 0; y < r; y++) for (int l = 0; l < LANES; l++) v[y][l] = l >= n ? 0 : r >= c ? in[(u + l) * r + y] : in[y * c + u + l];
        back(v, lr, w);
        for (int y = 0; y < r; y++) for (int l = 0; l < n; l++) t[y * c + u + l] = v[y][l];
    }
    for (int y = 0; y < r; y += LANES) {
        int n = imin(LANES, r - y);
        for (int x = 0; x < c; x++) for (int l = 0; l < LANES; l++) v[x][l] = l < n ? t[(y + l) * c + x] : 0;
        back(v, lc, w);
        for (int l = 0; l < n; l++) for (int x = 0; x < c; x++) out[(y + l) * stride + x] = v[x][l];
    }
}

void dct_small(const float *in, int stride, int r, int c, float *out)
{
    float t[32 * 32], k[32][32];
    for (int pass = 0; pass < 2; pass++) {
        int n = pass ? r : c, m = pass ? c : r;
        for (int u = 0; u < n; u++) for (int x = 0; x < n; x++) k[u][x] = (float)((u ? 1.41421356237309505 : 1) * cos(3.14159265358979323846 * u * (2 * x + 1) / (2 * n)) / n);
        for (int i = 0; i < m; i++) for (int u = 0; u < n; u++) {
            float s = 0;
            if (!pass) { for (int x = 0; x < n; x++) s += in[i * stride + x] * k[u][x]; t[i * c + u] = s; }
            else { for (int x = 0; x < n; x++) s += t[x * c + i] * k[u][x]; out[u * c + i] = s; }
        }
    }
}
