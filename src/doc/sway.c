#include "doc/sway.h"

#define NEAR .002f

const char *const sway_ids[SWAYS] = { "angle", "skew_x", "skew_y", "scale", "width", "height", "fade" };
const char *const sway_units[SWAYS] = { "\xC2\xB0", "\xC2\xB0", "\xC2\xB0", "%", "%", "%", "%" };

Sway sway_usual(int kind)
{
    static const float range[SWAYS] = { 90, 60, 60, 100, 100, 100, 100 };
    return (Sway){ 2, 16, range[kind], { { 0, 0 }, { 1, 0 } } };
}

bool sway_idle(const Sway *s)
{
    for (int i = 0; i < s->n; i++) if (s->at[i][1] != 0) return false;
    return true;
}

static float slope(const Sway *s, int i)
{
#define STEP(k) ((s->at[(k) + 1][1] - s->at[k][1]) / (s->at[(k) + 1][0] - s->at[k][0]))
    if (!i) return STEP(0);
    if (i == s->n - 1) return STEP(i - 1);
    float a = STEP(i - 1), b = STEP(i);
    return a * b <= 0 ? 0 : 2 * a * b / (a + b);
#undef STEP
}

float sway_at(const Sway *s, double way)
{
    if (s->n < 2 || !(s->cycle > 0)) return 0;
    float x = (float)(way / s->cycle - floor(way / s->cycle));
    int i = 0;
    while (i + 2 < s->n && x > s->at[i + 1][0]) i++;
    const float *a = s->at[i], *b = s->at[i + 1];
    float w = b[0] - a[0], u = fclamp((x - a[0]) / w, 0, 1), v = 1 - u;
    float y = a[1] * v * v * (1 + 2 * u) + b[1] * u * u * (1 + 2 * v) + w * u * v * (slope(s, i) * v - slope(s, i + 1) * u);
    return fclamp(y, fmin2(a[1], b[1]), fmax2(a[1], b[1]));
}

int sway_add(Sway *s, float x, float y)
{
    int i = 1;
    if (s->n < 2 || s->n == SWAY_POINTS) return -1;
    while (i < s->n && s->at[i][0] < x) i++;
    if (i == s->n || x - s->at[i - 1][0] < NEAR || s->at[i][0] - x < NEAR) return -1;
    memmove(s->at + i + 1, s->at + i, (size_t)(s->n++ - i) * sizeof *s->at);
    s->at[i][0] = x;
    s->at[i][1] = y;
    return i;
}

void sway_remove(Sway *s, int i)
{
    if (i < 1 || i >= s->n - 1) return;
    memmove(s->at + i, s->at + i + 1, (size_t)(--s->n - i) * sizeof *s->at);
}

void sway_move(Sway *s, int i, float x, float y)
{
    if (i > 0 && i < s->n - 1) s->at[i][0] = fclamp(x, s->at[i - 1][0] + NEAR, s->at[i + 1][0] - NEAR);
    s->at[i][1] = y;
}

static float more(float percent) { return fmax2(0, 1 + percent / 100); }

void sway_form(const Sway *all, double way, float r, float m[4], float *paints)
{
    m[0] = m[3] = r;
    m[1] = m[2] = 0;
    *paints = 1;
    if (!all) return;
    float v[SWAYS];
    for (int i = 0; i < SWAYS; i++) v[i] = sway_at(&all[i], way);
    float a = v[SWAY_ANGLE] * IRO_PI / 180, c = cosf(a), s = sinf(a), k = r * more(v[SWAY_SCALE]), w = k * more(v[SWAY_WIDTH]), h = k * more(v[SWAY_HEIGHT]);
    float sx = tanf(fclamp(v[SWAY_SKEW_X], -85, 85) * IRO_PI / 180), sy = tanf(fclamp(v[SWAY_SKEW_Y], -85, 85) * IRO_PI / 180);
    /* first its size, then the skew, and last it turns */
    m[0] = (c - s * sy) * w;
    m[1] = (c * sx - s) * h;
    m[2] = (s + c * sy) * w;
    m[3] = (s * sx + c) * h;
    *paints = fmin2(1, more(v[SWAY_FADE]));
}

float sway_most(const Sway *all)
{
    float k[SWAYS] = { 0 };
    if (!all) return 1;
    for (int i = SWAY_SCALE; i <= SWAY_HEIGHT; i++) {
        k[i] = more(all[i].at[0][1]);
        for (int p = 1; p < all[i].n; p++) k[i] = fmax2(k[i], more(all[i].at[p][1]));
    }
    return k[SWAY_SCALE] * fmax2(k[SWAY_WIDTH], k[SWAY_HEIGHT]);
}
