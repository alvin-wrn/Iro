#include "color/print.h"
#include "color/space.h"
#include "jobs/jobs.h"
#include "platform/win.h"

#define GRID 33

const char *const print_ids[PRINT_COUNT] = { "coated", "web" };

/* Solids on white paper, in sRGB: C, M, C+M, Y, C+Y, M+Y, C+M+Y and K. */
typedef struct { u32 solid[8]; float gain, most; } Condition;
static const Condition conditions[PRINT_COUNT] = {
    { { 0x009EE0, 0xE6007E, 0x312783, 0xFFED00, 0x009640, 0xE30613, 0x39352F, 0x1D1D1B }, .13f, 3.3f },
    { { 0x00AEEF, 0xEC008C, 0x2E3192, 0xFFF200, 0x00A651, 0xED1C24, 0x3B3632, 0x231F20 }, .17f, 3.0f },
};

typedef struct {
    float prim[16][3];                      /* light; bit 0 C, 1 M, 2 Y, 3 K */
    u8 (*inks)[4];                          /* for a grid of sRGB */
    u8 (*proof)[4];
    volatile LONG state;                    /* 0 nothing, 1 the primaries, 2 being made, 3 all */
} Made;
static Made made[PRINT_COUNT];
static SRWLOCK lock = SRWLOCK_INIT;

static void primaries(Print p)
{
    Made *m = &made[p];
    if (m->state) return;
    AcquireSRWLockExclusive(&lock);
    if (!m->state) {
        const u32 *s = conditions[p].solid;
        for (int i = 0; i < 16; i++) {
            u32 c = i & 7 ? s[(i & 7) - 1] : 0xFFFFFF;
            for (int k = 0; k < 3; k++) {
                float v = srgb_to_linear((u8)(c >> (16 - 8 * k)));
                if (i & 8) v = srgb_to_linear((u8)(s[7] >> (16 - 8 * k))) * (.25f + .75f * v);
                m->prim[i][k] = v;
            }
        }
        InterlockedExchange(&m->state, 1);
    }
    ReleaseSRWLockExclusive(&lock);
}

float print_most_ink(Print p) { return conditions[p].most; }

void print_to_linear(Print p, const float ink[4], float o[3])
{
    primaries(p);
    float a[4], gain = conditions[p].gain;
    for (int i = 0; i < 4; i++) {
        float v = fclamp(ink[i], 0, 1);
        a[i] = v + 4 * gain * v * (1 - v);
    }
    float w[16] = { 1 };
    for (int i = 0; i < 4; i++) for (int k = 0; k < 1 << i; k++) { w[k | 1 << i] = w[k] * a[i]; w[k] *= 1 - a[i]; }
    o[0] = o[1] = o[2] = 0;
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) o[k] += w[i] * made[p].prim[i][k];
}

u32 print_to_rgb(Print p, const float ink[4])
{
    float v[3];
    print_to_linear(p, ink, v);
    return 0xFF000000u | (u32)linear_to_srgb(v[0]) << 16 | (u32)linear_to_srgb(v[1]) << 8 | linear_to_srgb(v[2]);
}

/* ---- the way back ---- */

/* The eye judges by something close to the cube root of light. */
static void seen(Print p, const float ink[4], float o[3])
{
    print_to_linear(p, ink, o);
    float y = .2126f * o[0] + .7152f * o[1] + .0722f * o[2];
    float r = cbrtf(o[0]), g = cbrtf(o[1]), b = cbrtf(o[2]);
    o[0] = cbrtf(y) * 1.6f;
    o[1] = (r - g) * .8f;
    o[2] = ((r + g) * .5f - b) * .5f;
}

static float error(const float a[3], const float b[3])
{
    float d = 0;
    for (int i = 0; i < 3; i++) d += (a[i] - b[i]) * (a[i] - b[i]);
    return d;
}

static void solve(Print p, const float rgb[3], u8 out[4])
{
    float hi = fmax2(rgb[0], fmax2(rgb[1], rgb[2])), want[3], ink[4], now[3];
    float light[3] = { srgb_to_linear((u8)(rgb[0] * 255 + .5f)), srgb_to_linear((u8)(rgb[1] * 255 + .5f)), srgb_to_linear((u8)(rgb[2] * 255 + .5f)) };
    float y = .2126f * light[0] + .7152f * light[1] + .0722f * light[2], r = cbrtf(light[0]), g = cbrtf(light[1]), b = cbrtf(light[2]);
    want[0] = cbrtf(y) * 1.6f;
    want[1] = (r - g) * .8f;
    want[2] = ((r + g) * .5f - b) * .5f;
    /* black takes over from the three colours little by little, from the middle on */
    float depth = fclamp((1 - hi - .2f) / .8f, 0, 1);
    ink[3] = .95f * powf(depth, 1.4f);
    for (int i = 0; i < 3; i++) ink[i] = fclamp((1 - rgb[i]) * (1 - ink[3] * .5f), 0, 1);
    seen(p, ink, now);
    float err = error(now, want), damp = 1e-3f;
    for (int turn = 0; turn < 40 && err > 1e-7f; turn++) {
        float j[3][3], a[3][4] = { { 0 } };
        for (int k = 0; k < 3; k++) {
            float t[4] = { ink[0], ink[1], ink[2], ink[3] }, v[3], h = ink[k] > .5f ? -.01f : .01f;
            t[k] += h;
            seen(p, t, v);
            for (int i = 0; i < 3; i++) j[i][k] = (v[i] - now[i]) / h;
        }
        for (int i = 0; i < 3; i++) {
            for (int k = 0; k < 3; k++) for (int m = 0; m < 3; m++) a[i][k] += j[m][i] * j[m][k];
            for (int m = 0; m < 3; m++) a[i][3] += j[m][i] * (want[m] - now[m]);
            a[i][i] += damp;
            /* an ink that is at its end and pushes outwards stays out of it */
            if ((ink[i] <= 0 && a[i][3] < 0) || (ink[i] >= 1 && a[i][3] > 0)) { a[i][0] = a[i][1] = a[i][2] = a[i][3] = 0; a[i][i] = 1; }
        }
        for (int i = 0; i < 3; i++)
            for (int k = 0; k < 3; k++) {
                if (k == i) continue;
                float f = a[k][i] / a[i][i];
                for (int m = i; m < 4; m++) a[k][m] -= f * a[i][m];
            }
        float t[4] = { 0, 0, 0, ink[3] }, v[3];
        for (int i = 0; i < 3; i++) t[i] = fclamp(ink[i] + fclamp(a[i][3] / a[i][i], -.3f, .3f), 0, 1);
        seen(p, t, v);
        float e = error(v, want);
        if (e < err) {
            bool done = err - e < 1e-9f;
            memcpy(ink, t, sizeof ink);
            memcpy(now, v, sizeof now);
            err = e;
            damp = fmax2(damp * .3f, 1e-6f);
            if (done) break;
        } else if ((damp *= 8) > 100) break;
    }
    float sum = ink[0] + ink[1] + ink[2], room = conditions[p].most - ink[3];
    for (int i = 0; i < 3 && sum > room; i++) ink[i] *= room / sum;
    for (int i = 0; i < 4; i++) out[i] = (u8)(fclamp(ink[i], 0, 1) * 255 + .5f);
}

static void slab(int r, void *ctx)
{
    Print p = *(Print *)ctx;
    Made *m = &made[p];
    for (int g = 0; g < GRID; g++)
        for (int b = 0; b < GRID; b++) {
            int i = (r * GRID + g) * GRID + b;
            float rgb[3] = { (float)r / (GRID - 1), (float)g / (GRID - 1), (float)b / (GRID - 1) }, ink[4];
            solve(p, rgb, m->inks[i]);
            if (r == GRID - 1 && g == GRID - 1 && b == GRID - 1) memset(m->inks[i], 0, 4);      /* white is bare paper */
            for (int k = 0; k < 4; k++) ink[k] = (float)m->inks[i][k] / 255;
            u32 c = print_to_rgb(p, ink);
            m->proof[i][0] = (u8)c;
            m->proof[i][1] = (u8)(c >> 8);
            m->proof[i][2] = (u8)(c >> 16);
        }
}

void print_prepare(Print p)
{
    static SRWLOCK making = SRWLOCK_INIT;
    Made *m = &made[p];
    if (m->state == 3) return;
    primaries(p);
    AcquireSRWLockExclusive(&making);
    if (m->state != 3) {
        m->inks = mem_alloc(GRID * GRID * GRID * sizeof *m->inks);
        m->proof = mem_alloc(GRID * GRID * GRID * sizeof *m->proof);
        jobs_for(GRID, slab, &p);
        InterlockedExchange(&m->state, 3);
    }
    ReleaseSRWLockExclusive(&making);
}

bool print_ready(Print p) { return made[p].state == 3; }

/* Between the eight points of the grid around the colour. */
static void look(const u8 (*t)[4], u32 c, int n, u8 *out)
{
    int at = 0, f[3], step[3] = { GRID * GRID, GRID, 1 };
    for (int i = 0; i < 3; i++) {
        int v = (int)(c >> (16 - 8 * i) & 255) * (GRID - 1), k = v / 255;
        if (k == GRID - 1) k--;
        f[i] = v - k * 255;
        at += k * step[i];
    }
    u32 w[8];
    for (int i = 0; i < 8; i++) w[i] = (u32)((i & 4 ? f[0] : 255 - f[0]) * (i & 2 ? f[1] : 255 - f[1])) * (u32)(i & 1 ? f[2] : 255 - f[2]);
    for (int k = 0; k < n; k++) {
        u64 s = 0;
        for (int i = 0; i < 8; i++) s += (u64)w[i] * t[at + (i & 4 ? step[0] : 0) + (i & 2 ? step[1] : 0) + (i & 1)][k];
        out[k] = (u8)((s + 255 * 255 * 255 / 2) / (255 * 255 * 255));
    }
}

void print_from_rgb(Print p, u32 rgb, u8 ink[4])
{
    print_prepare(p);
    look((const u8 (*)[4])made[p].inks, rgb, 4, ink);
}

u32 print_proof(Print p, u32 rgb)
{
    u8 o[3];
    if (made[p].state != 3) return rgb;
    look((const u8 (*)[4])made[p].proof, rgb, 3, o);
    return 0xFF000000u | (u32)o[2] << 16 | (u32)o[1] << 8 | o[0];
}
