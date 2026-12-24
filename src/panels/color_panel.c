/* The colour selector: a ring for the hue and a square for the rest. */
#include "app/commands.h"
#include "core/str.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "tools/color.h"
#include "ui/widgets.h"

static Scroll scroll;
static int model;               /* 0: HSV, 1: RGB */

static void knob(float x, float y, u32 c)
{
    float r = dp(8);
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, 0x66000000);
    r -= 1;
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, 0xFFFFFFFF);
    r -= dp(2);
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, c);
}

static void wheel(Rect r)
{
    Hsv c = color_hsv();
    float cx = floorf((r.x0 + r.x1) / 2), cy = floorf((r.y0 + r.y1) / 2), R = floorf(fmin2(rect_w(r), rect_h(r)) / 2), th = dp(16);
    float half = floorf((R - th - dp(8)) * .7071f);
    Rect sq = { cx - half, cy - half, cx + half, cy + half };
    float dx = in.x - cx, dy = in.y - cy, dist = hypotf(dx, dy);

    Act s = ui_act(ui_id("square", 0), sq);
    if (s.held) {
        c.s = fclamp((in.x - sq.x0) / rect_w(sq), 0, 1);
        c.v = 1 - fclamp((in.y - sq.y0) / rect_h(sq), 0, 1);
        color_set_hsv(c);
    }
    u32 ring_id = ui_id("ring", 0);
    bool on_ring = dist <= R && dist >= R - th - dp(4);
    Act h = on_ring || ui_active() == ring_id ? ui_act(ring_id, (Rect){ cx - R, cy - R, cx + R, cy + R }) : (Act){ 0 };
    if (h.held) {
        float t = atan2f(dx, -dy) / (2 * IRO_PI);
        c.h = t < 0 ? t + 1 : t;
        color_set_hsv(c);
    }

    draw_hue_ring(cx, cy, R, th);
    u32 hue = hsv_to_rgb((Hsv){ c.h, 1, 1 });
    draw_gradient(sq, dp(4), 0xFFFFFFFF, hue, 0xFF000000, 0xFF000000);
    float a = c.h * 2 * IRO_PI, m = R - th / 2;
    knob(cx + sinf(a) * m, cy - cosf(a) * m, hue);
    knob(sq.x0 + c.s * rect_w(sq), sq.y0 + (1 - c.v) * rect_h(sq), color_rgb());
}

static void swatches(Rect r)
{
    Rect old = { r.x0 + dp(18), r.y0 + dp(10), r.x0 + dp(46), r.y1 }, now = { r.x0, r.y0, r.x0 + dp(32), r.y0 + dp(32) };
    draw_rect(old, dp(6), color_other());
    draw_rect(rect_inset(now, -dp(2)), dp(8), theme.surface);
    draw_rect(now, dp(6), color_rgb());
    Rect swap = rect(r.x0 + dp(54), r.y0 + dp(7), dp(28), dp(28));
    if (icon_button(ui_id("swap", 0), swap, "swap", tr("color.swap"), false)) color_swap();

    char hex[16];
    snprintf(hex, sizeof hex, "#%06X", color_rgb() & 0xFFFFFF);
    if (text_field(ui_id("hex", 0), (Rect){ r.x1 - dp(92), r.y0 + dp(7), r.x1, r.y0 + dp(35) }, hex, sizeof hex, ALIGN_CENTER)) {
        u32 c;
        if (parse_hex_color(hex, &c)) color_set_rgb(c);
    }
}

static void sliders(Rect r)
{
    static const char *const names[2][3] = { { "color.h", "color.s", "color.v" }, { "color.r", "color.g", "color.b" } };
    static const double most[2][3] = { { 360, 100, 100 }, { 255, 255, 255 } };
    static const char *const units[2][3] = { { "\xC2\xB0", " %", " %" }, { "", "", "" } };
    Hsv c = color_hsv();
    u32 rgb = color_rgb();
    double v[3] = { c.h * 360, c.s * 100, c.v * 100 };
    if (model) for (int i = 0; i < 3; i++) v[i] = rgb >> (16 - 8 * i) & 255;
    bool changed = false;
    for (int i = 0; i < 3; i++) {
        changed |= slider(ui_id(names[model][i], 0), cut_top(&r, dp(SLIDER_H)), tr(names[model][i]), &v[i], 0, most[model][i], 1, units[model][i]);
        cut_top(&r, dp(4));
    }
    if (!changed) return;
    if (model) color_set_rgb(0xFF000000u | (u32)v[0] << 16 | (u32)v[1] << 8 | (u32)v[2]);
    else color_set_hsv((Hsv){ (float)v[0] / 360, (float)v[1] / 100, (float)v[2] / 100 });
}

static void draw(Rect r, void *user)
{
    (void)user;
    if (ui_over(r) && in.released[MOUSE_RIGHT]) command_menu("color", (Rect){ in.x, in.y, in.x, in.y });
    r = rect_inset(r, dp(12));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0, d = fclamp(rect_w(c), dp(120), dp(230));
    wheel(cut_top(&c, d));
    cut_top(&c, dp(12));
    swatches(cut_top(&c, dp(42)));
    cut_top(&c, dp(10));
    static const char *const models[] = { "HSV", "RGB" };
    segments(ui_id("model", 0), cut_top(&c, dp(28)), models, 2, &model, 0);
    cut_top(&c, dp(8));
    sliders(cut_top(&c, dp(SLIDER_H * 3 + 12)));
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}

void panel_color_register(void)
{
    panel_add(&(Panel){ .id = "color", .title = "panel.color", .icon = "color", .home = HOME_RIGHT, .size = 280, .draw = draw });
}
