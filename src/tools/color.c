#include "tools/color.h"
#include "ui/ui.h"

static Hsv now = { .089431f, .188940f, .850980f };  /* the accent of Iro */
static Hsv other = { 0, 0, 1 };

static float ramp(float h, float shift)
{
    float t = fmodf(h * 6 + shift, 6);
    return fclamp(fabsf(t - 3) - 1, 0, 1);
}

u32 hsv_to_rgb(Hsv c)
{
    static const float shift[3] = { 0, 4, 2 };
    u32 out = 0xFF;
    for (int i = 0; i < 3; i++) out = out << 8 | (u32)(c.v * (1 - c.s + c.s * ramp(c.h, shift[i])) * 255 + .5f);
    return out;
}

Hsv rgb_to_hsv(u32 c, Hsv old)
{
    float r = (float)(c >> 16 & 255) / 255, g = (float)(c >> 8 & 255) / 255, b = (float)(c & 255) / 255;
    float hi = fmax2(r, fmax2(g, b)), lo = fmin2(r, fmin2(g, b)), d = hi - lo;
    Hsv o = { old.h, old.s, hi };
    if (hi > 0) o.s = d / hi;
    if (d > 0) {
        float h = hi == r ? (g - b) / d : hi == g ? 2 + (b - r) / d : 4 + (r - g) / d;
        o.h = (h < 0 ? h + 6 : h) / 6;
    }
    return o;
}

Hsv color_hsv(void) { return now; }
u32 color_rgb(void) { return hsv_to_rgb(now); }
u32 color_other(void) { return hsv_to_rgb(other); }
static void (*listener[8])(void);
static int listeners;
void color_on_change(void (*fn)(void))
{
    for (int i = 0; i < listeners; i++) if (listener[i] == fn) return;
    if (listeners < COUNT(listener)) listener[listeners++] = fn;
}
static void changed(void) { ui_dirty_all(); for (int i = 0; i < listeners; i++) listener[i](); }
void color_set_hsv(Hsv c) { now = c; changed(); }

void color_set_rgb(u32 c)
{
    if ((c & 0xFFFFFF) != (color_rgb() & 0xFFFFFF)) color_set_hsv(rgb_to_hsv(c, now));
}

void color_swap(void)
{
    Hsv t = now;
    now = other;
    other = t;
    changed();
}
