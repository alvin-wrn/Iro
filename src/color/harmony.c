#include "color/harmony.h"

const char *const harmony_ids[HARMONIES] = { "complement", "split", "triad", "square", "tetrad", "analogous", "one" };

static const struct { int n, own; float at[HARMONY_MOST]; } way[HARMONIES] = {
    { 2, 0, { 0, 180 } }, { 3, 0, { 0, 150, 210 } }, { 3, 0, { 0, 120, 240 } }, { 4, 0, { 0, 90, 180, 270 } },
    { 4, 0, { 0, 60, 180, 240 } }, { 5, 2, { -60, -30, 0, 30, 60 } }, { 5, 2, { 0, 0, 0, 0, 0 } },
};

int harmony_turns(Harmony h, float turn[HARMONY_MOST])
{
    for (int i = 0; i < way[h].n; i++) turn[i] = way[h].at[i] / 360;
    return way[h].n;
}

bool harmony_is_own(Harmony h, int column) { return column == way[h].own; }

static float ramp(float h, float shift)
{
    float t = fmodf(h * 6 + shift, 6);
    return fclamp(fabsf(t - 3) - 1, 0, 1);
}

u32 harmony_color(Harmony h, u32 rgb, float hue, int column, int tone)
{
    static const float mix[HARMONY_TONES] = { .66f, .33f, 0, .3f, .6f };
    static const float shift[3] = { 0, 4, 2 };
    float c[3] = { (float)(rgb >> 16 & 255) / 255, (float)(rgb >> 8 & 255) / 255, (float)(rgb & 255) / 255 };
    if (!harmony_is_own(h, column)) {
        float v = fmax2(c[0], fmax2(c[1], c[2])), low = fmin2(c[0], fmin2(c[1], c[2])), s = v > 0 ? (v - low) / v : 0;
        hue += way[h].at[column] / 360;
        hue -= floorf(hue);
        if (h == HARMONY_ONE) s = column < 2 ? s * (float)(column + 1) / 3 : s + (1 - s) * (float)(column - 2) / 3 * (s > 0);
        for (int i = 0; i < 3; i++) c[i] = v * (1 - s + s * ramp(hue, shift[i]));
    }
    u32 out = 0xFF;
    for (int i = 0; i < 3; i++) out = out << 8 | (u32)((c[i] + ((tone < HARMONY_TONES / 2 ? 1 : 0) - c[i]) * mix[tone]) * 255 + .5f);
    return out;
}
