#include "doc/tip.h"

#define NEAR .005f              /* no two points are nearer than this */

const char *const tip_ids[TIP_SHAPES] = { "hard", "medium", "soft", "air", "ring", "hollow" };

BrushTip tip_like(TipShape s)
{
    static const BrushTip all[TIP_SHAPES] = {
        [TIP_HARD] = { 3, { { 0, 1 }, { .97f, 1 }, { 1, 0 } } },
        [TIP_MEDIUM] = { 3, { { 0, 1 }, { .8f, 1 }, { 1, 0 } } },
        [TIP_SOFT] = { 2, { { 0, 1 }, { 1, 0 } } },
        [TIP_AIR] = { 4, { { 0, 1 }, { .3f, .6f }, { .6f, .18f }, { 1, 0 } } },
        [TIP_RING] = { 4, { { 0, 0 }, { .55f, 0 }, { .78f, 1 }, { 1, 0 } } },
        [TIP_HOLLOW] = { 4, { { 0, .2f }, { .6f, .35f }, { .87f, 1 }, { 1, 0 } } },
    };
    return all[s];
}

int tip_which(const BrushTip *t)
{
    for (int s = 0; s < TIP_SHAPES; s++) {
        BrushTip k = tip_like((TipShape)s);
        if (k.n == t->n && !memcmp(k.at, t->at, (size_t)k.n * sizeof *k.at)) return s;
    }
    return -1;
}

void tip_table(const BrushTip *t, float out[TIP_TABLE + 1])
{
    float step[TIP_POINTS], slope[TIP_POINTS];
    int n = t->n;
    for (int i = 0; i + 1 < n; i++) step[i] = (t->at[i + 1][1] - t->at[i][1]) / (t->at[i + 1][0] - t->at[i][0]);
    slope[0] = slope[n - 1] = 0;
    for (int i = 1; i + 1 < n; i++) {
        /* nothing where it turns, and if not the mean of both that does not go past them */
        float a = step[i - 1], b = step[i];
        slope[i] = a * b <= 0 ? 0 : 2 * a * b / (a + b);
    }
    for (int k = 0, i = 0; k <= TIP_TABLE; k++) {
        float x = (float)k / TIP_TABLE;
        while (i + 2 < n && x > t->at[i + 1][0]) i++;
        float w = t->at[i + 1][0] - t->at[i][0], u = fclamp((x - t->at[i][0]) / w, 0, 1), v = 1 - u;
        out[k] = fclamp(t->at[i][1] * v * v * (1 + 2 * u) + t->at[i + 1][1] * u * u * (1 + 2 * v) + w * u * v * (slope[i] * v - slope[i + 1] * u), 0, 1);
    }
}

int tip_add(BrushTip *t, float x, float y)
{
    int i = 1;
    if (t->n < 2 || t->n == TIP_POINTS) return -1;
    while (i < t->n && t->at[i][0] < x) i++;
    if (i == t->n || x - t->at[i - 1][0] < NEAR || t->at[i][0] - x < NEAR) return -1;
    memmove(t->at + i + 1, t->at + i, (size_t)(t->n++ - i) * sizeof *t->at);
    t->at[i][0] = x;
    t->at[i][1] = fclamp(y, 0, 1);
    return i;
}

void tip_remove(BrushTip *t, int i)
{
    if (i < 1 || i >= t->n - 1) return;
    memmove(t->at + i, t->at + i + 1, (size_t)(--t->n - i) * sizeof *t->at);
}

void tip_move(BrushTip *t, int i, float x, float y)
{
    if (i > 0 && i < t->n - 1) t->at[i][0] = fclamp(x, t->at[i - 1][0] + NEAR, t->at[i + 1][0] - NEAR);
    t->at[i][1] = fclamp(y, 0, 1);
}
