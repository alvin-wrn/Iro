#include "ui/relief.h"
#include "jobs/jobs.h"

#define RISE .716f                      /* of its radius, seen from the side */
#define DROP .346f                      /* its middle is under that of the square, to leave room for what rises */
#define FINE 2

typedef struct { float c, s, flat, rise, low; } Look;

static Look look_of(const Relief *v)
{
    float a = v->yaw * IRO_PI / 180, p = v->pitch * IRO_PI / 180;
    return (Look){ cosf(a), sinf(a), sinf(p), RISE * cosf(p), DROP * cosf(p) };
}

bool relief_turn(Relief *v, u32 id, Rect r)
{
    if (ui_over(r) && in.pressed[MOUSE_MIDDLE] && !in.down[MOUSE_LEFT]) {
        static const Relief usual = RELIEF_USUAL;
        if (in.clicks == 2) *v = usual;
        v->turning = true;
        v->x = in.x;
        v->y = in.y;
        ui_grab(id);
        ui_dirty_all();
    }
    if (!v->turning) return false;
    if (in.x != v->x || in.y != v->y) {
        v->yaw = remainderf(v->yaw + (in.x - v->x) / dp(1) * .6f, 360);
        v->pitch = fclamp(v->pitch + (in.y - v->y) / dp(1) * .4f, 5, 85);
        v->x = in.x;
        v->y = in.y;
        ui_dirty_all();
    }
    if (!in.down[MOUSE_MIDDLE]) v->turning = false;
    ui_set_cursor(CURSOR_MOVE);
    return true;
}

bool relief_same(const Relief *a, const Relief *b) { return a->yaw == b->yaw && a->pitch == b->pitch; }

void relief_put(const Relief *v, const Ground *g, float x, float y, float h, float *sx, float *sy)
{
    Look l = look_of(v);
    *sx = g->cx + (x * l.c - y * l.s) * g->r;
    *sy = g->cy + (l.low - (x * l.s + y * l.c) * l.flat - h * l.rise) * g->r;
}

float relief_rise(const Relief *v, const Ground *g) { return fmax2(.25f, look_of(v).rise) * g->r; }

/* ---- the picture ---- */

typedef struct { Look l; u32 *out; int w; float r; ReliefLook look; const void *of; } Work;

/* X, Y: as they are seen, from left to right and from the front to the back. */
static void see(const Work *w, float X, float Y, float o[4])
{
    w->look(w->of, X * w->l.c + Y * w->l.s, Y * w->l.c - X * w->l.s, o);
}

/* Each column from the front to the back, and only what rises over what was already there is seen. */
static void column(int x, void *ctx)
{
    const Work *w = ctx;
    float c = (float)w->w / 2, X = ((float)x + .5f - c) / w->r, base = c + w->l.low * w->r;
    for (int y = 0; y < w->w; y++) w->out[(size_t)y * (size_t)w->w + (size_t)x] = theme.surface;
    if (fabsf(X) >= 1) return;
    float end = sqrtf(1 - X * X), top = base + end * w->l.flat * w->r;
    int steps = imax(2, (int)(2 * end * w->r));
    u32 dark = color_mix(theme.press, theme.muted, .25f);
    for (int i = 0; i <= steps; i++) {
        float Y = -end + 2 * end * (float)i / (float)steps, h[4], side[4], back[4];
        see(w, X, Y, h);
        float s = base - Y * w->l.flat * w->r - h[3] * w->l.rise * w->r;
        if (s >= top) continue;
        see(w, X + .02f, Y, side);
        see(w, X, Y + .02f, back);
        float light = fclamp(.86f + (side[3] - h[3]) * 5 + (back[3] - h[3]) * 2.5f, .45f, 1.15f), k = .25f + .75f * h[3];
        /* rings and axes, to follow the shape */
        float px = X * w->l.c + Y * w->l.s, py = Y * w->l.c - X * w->l.s, d = hypotf(X, Y);
        float mark = fminf(fabsf(d * 4 - roundf(d * 4)) / 4, fmin2(fabsf(px), fabsf(py))) * w->r / FINE;
        if (mark < .6f) light *= .82f;
        u32 color = 0xFF000000;
        for (int e = 0; e < 3; e++) {
            float v = ((float)(dark >> 8 * e & 255) / 255 * (1 - k) + (h[3] > 0 ? h[e] / h[3] : 0) * k) * light;
            color |= (u32)(fclamp(v, 0, 1) * 255 + .5f) << 8 * e;
        }
        if (!i) color = color_mix(dark, theme.surface, .4f);
        for (int y = imax(0, (int)ceilf(s)); y < imin(w->w, (int)ceilf(top)); y++) w->out[(size_t)y * (size_t)w->w + (size_t)x] = color;
        top = s;
    }
}

void relief_paint(const Relief *v, u32 *out, int w, float r, ReliefLook look, const void *of)
{
    Work k = { look_of(v), out, w, r, look, of };
    jobs_for(w, column, &k);
}

bool relief_pick(const Relief *v, const Ground *g, ReliefLook look, const void *of, float sx, float sy, float *x, float *y)
{
    Work w = { .l = look_of(v), .look = look, .of = of };
    float X = (sx - g->cx) / g->r, at = (sy - g->cy) / g->r, h[4];
    if (fabsf(X) >= 1) return false;
    float end = sqrtf(1 - X * X);
    int steps = imax(2, (int)(2 * end * g->r * 2));
    for (int i = 0; i <= steps; i++) {
        float Y = -end + 2 * end * (float)i / (float)steps;
        if (!i && at > w.l.low + end * w.l.flat) return false;          /* in front of it */
        see(&w, X, Y, h);
        if (w.l.low - Y * w.l.flat - h[3] * w.l.rise > at) continue;
        *x = X * w.l.c + Y * w.l.s;
        *y = Y * w.l.c - X * w.l.s;
        return true;
    }
    return false;
}

void relief_knob(float x, float y, float r, u32 c, bool on, float a)
{
    draw_rect((Rect){ x - r - 1, y - r - 1, x + r + 1, y + r + 1 }, r + 1, color_alpha(0xFF000000, .45f * a));
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, color_alpha(on ? theme.accent : 0xFFFFFFFF, a));
    r -= dp(2);
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, color_alpha(c | 0xFF000000, a));
}
