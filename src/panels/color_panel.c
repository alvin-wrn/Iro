/* The colour selector: a ring for the hue and a square for the rest. */
#include "app/commands.h"
#include "core/str.h"
#include "doc/document.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "panels/panel.h"
#include "panels/swatches.h"
#include "tools/color.h"
#include "ui/values.h"

static Scroll scroll;

static void knob(float x, float y, u32 c)
{
    float r = dp(6);
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, 0x66000000);
    r -= 1;
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, 0xFFFFFFFF);
    r -= dp(2);
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, c);
}

static void wheel(Rect r)
{
    Hsv c = color_hsv();
    float cx = floorf((r.x0 + r.x1) / 2), cy = floorf((r.y0 + r.y1) / 2), R = floorf(fmin2(rect_w(r), rect_h(r)) / 2), th = dp(12);
    float half = floorf((R - th - dp(5)) * .7071f);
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
    if (swatches.on) {                  /* where those that go with it are */
        float turn[HARMONY_MOST], from;
        u32 of = swatches_base(&from);
        int n = harmony_turns((Harmony)swatches.harmony, turn);
        for (int i = 0; i < n; i++) {
            float t = (from + turn[i]) * 2 * IRO_PI, x = cx + sinf(t) * m, y = cy - cosf(t) * m, k = dp(4);
            draw_rect((Rect){ x - k - 1, y - k - 1, x + k + 1, y + k + 1 }, k + 1, 0x90000000);
            draw_rect((Rect){ x - k, y - k, x + k, y + k }, k, harmony_color((Harmony)swatches.harmony, of, from, i, HARMONY_TONES / 2));
        }
    }
    knob(cx + sinf(a) * m, cy - cosf(a) * m, hue);
    knob(sq.x0 + c.s * rect_w(sq), sq.y0 + (1 - c.v) * rect_h(sq), color_rgb());
}

static void in_use(Rect r)
{
    Rect old = { r.x0 + dp(14), r.y0 + dp(8), r.x0 + dp(34), r.y1 }, now = { r.x0, r.y0, r.x0 + dp(24), r.y1 - dp(6) };
    draw_rect(old, dp(3), color_other());
    draw_rect(rect_inset(now, -dp(2)), dp(4), theme.surface);
    draw_rect(now, dp(3), color_rgb());
    float cy = floorf((r.y0 + r.y1) / 2), h = dp(ROW_H);
    if (small_button(ui_id("swap", 0), rect(r.x0 + dp(40), cy - h / 2, h, h), "swap", tr("color.swap"), true)) color_swap();
    if (icon_button(ui_id("swatches", 0), rect(r.x0 + dp(64), cy - h / 2, h, h), "swatches", tr("swatch.show"), swatches.on)) { swatches.on = !swatches.on; ui_dirty_all(); }

    char hex[16];
    snprintf(hex, sizeof hex, "#%06X", color_rgb() & 0xFFFFFF);
    if (text_field(ui_id("hex", 0), rect(r.x1 - dp(78), cy - h / 2, dp(78), h), hex, sizeof hex, ALIGN_CENTER)) {
        u32 c;
        if (parse_hex_color(hex, &c)) color_set_rgb(c);
    }
}

/* ---- naming it by numbers ---- */

enum { BY_HSB, BY_RGB, BY_HSL, BY_CMYK, BY_GRAY, MODELS };
static int model;

static Print press(void) { return project_current() ? project_current()->print : PRINT_COATED; }
static void prepared(void *u) { (void)u; ui_dirty_all(); }
static void prepare(void *u) { print_prepare((Print)(intptr_t)u); jobs_to_ui(prepared, NULL); }

/* What the numbers were before: a colour of ink has many, and a grey no hue. */
static struct { u32 rgb; int model; Print print; double v[4]; } last = { .model = -1 };

static bool read_color(double v[4])
{
    u32 c = color_rgb();
    if (last.model == model && last.rgb == c && last.print == press()) { memcpy(v, last.v, sizeof last.v); return true; }
    Hsv h = color_hsv();
    float hsl[3];
    u8 ink[4];
    switch (model) {
    case BY_HSB: v[0] = h.h * 360; v[1] = h.s * 100; v[2] = h.v * 100; break;
    case BY_RGB: for (int i = 0; i < 3; i++) v[i] = c >> (16 - 8 * i) & 255; break;
    case BY_HSL: rgb_to_hsl(c, hsl, h.h); v[0] = hsl[0] * 360; v[1] = hsl[1] * 100; v[2] = hsl[2] * 100; break;
    case BY_GRAY: v[0] = 100 - color_grey(c) / 2.55; break;
    default:
        if (!print_ready(press())) {
            static bool asked[PRINT_COUNT];
            if (!asked[press()]) { asked[press()] = true; jobs_run(prepare, (void *)(intptr_t)press()); }
            return false;
        }
        print_from_rgb(press(), c, ink);
        for (int i = 0; i < 4; i++) v[i] = ink[i] / 2.55;
    }
    return true;
}

static void write_color(const double v[4])
{
    float f[4];
    for (int i = 0; i < 4; i++) f[i] = (float)v[i] / 100;
    if (model == BY_HSB) color_set_hsv((Hsv){ (float)v[0] / 360, f[1], f[2] });
    else if (model == BY_RGB) color_set_rgb(0xFF000000u | (u32)v[0] << 16 | (u32)v[1] << 8 | (u32)v[2]);
    else if (model == BY_HSL) { f[0] = (float)v[0] / 360; color_set_rgb(hsl_to_rgb(f)); }
    else if (model == BY_CMYK) color_set_rgb(print_to_rgb(press(), f));
    else color_set_rgb(0xFF000000u | (u32)((100 - v[0]) * 2.55 + .5) * 0x10101u);
    last.rgb = color_rgb();
    last.model = model;
    last.print = press();
    memcpy(last.v, v, sizeof last.v);
}

static void sliders(Rect *r)
{
    static const char *const names[MODELS][4] = {
        { "color.h", "color.s", "color.v" }, { "color.r", "color.g", "color.b" }, { "color.h", "color.s", "color.l" },
        { "color.c", "color.m", "color.y", "color.k" }, { "color.k" },
    };
    static const int count[MODELS] = { 3, 3, 3, 4, 1 };
    double v[4] = { 0 };
    bool changed = false;
    if (!read_color(v)) { cut_top(r, dp(ROW_H + ROW_GAP)); return; }
    /* one row, with the initials of the model: the names are said by the mouse over them */
    static const char *const initials[MODELS] = { "HSB", "RGB", "HSL", "CMYK", "K" };
    int n = count[model];
    Rect row = cut_top(r, dp(ROW_H));
    cut_top(r, dp(ROW_GAP));
    float gap = dp(n > 3 ? 6 : 10), w = floorf((rect_w(row) - gap * (float)(n - 1)) / (float)imax(n, 3));
    for (int i = 0; i < n; i++) {
        bool hue = i == 0 && (model == BY_HSB || model == BY_HSL);
        char one[2] = { initials[model][i], 0 };
        Rect at = cut_left(&row, w);
        cut_left(&row, gap);
        u32 id = ui_id(names[model][i], model);
        changed |= value_short(id, at, one, 13, &v[i], 0, hue ? 360 : model == BY_RGB ? 255 : 100, hue ? "\xC2\xB0" : model == BY_RGB || n > 3 ? "" : " %");
        if (ui_over(at) && !text_field_open(id)) ui_tip(id, at, tr(names[model][i]));
    }
    if (changed) write_color(v);
    if (model != BY_CMYK) return;
    char s[96];
    double ink = v[0] + v[1] + v[2] + v[3], most = print_most_ink(press()) * 100;
    snprintf(s, sizeof s, "%s: %.0f %% / %.0f %%", tr("color.ink"), ink, most);
    draw_text(cut_top(r, dp(16)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, ink > most + 1 ? theme.danger : theme.muted, s);
}

/* A project for ink is thought of in inks, and one of greys in greys. */
static void follow_project(void)
{
    static u32 of;
    static ColorMode mode;
    const Project *p = project_current();
    if (!p || (p->id == of && p->mode == mode)) return;
    of = p->id;
    mode = p->mode;
    static const int first[CM_COUNT] = { BY_RGB, BY_HSB, BY_CMYK, BY_GRAY, BY_GRAY };
    model = first[mode];
}

static void draw(Rect r, void *user)
{
    (void)user;
    follow_project();
    if (ui_over(r) && in.released[MOUSE_RIGHT] && !ui_active()) command_menu("color", (Rect){ in.x, in.y, in.x, in.y });
    r = rect_inset(r, dp(8));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0, d = fclamp(rect_w(c), dp(100), dp(150));
    wheel(cut_top(&c, d));
    cut_top(&c, dp(8));
    in_use(cut_top(&c, dp(30)));
    cut_top(&c, dp(6));
    if (swatches.on) swatches_draw(&c);
    static const char *const models[MODELS] = { "HSB", "RGB", "HSL", "CMYK", "K" };
    segments(ui_id("model", 0), cut_top(&c, dp(ROW_H)), models, MODELS, &model, 0);
    cut_top(&c, dp(ROW_GAP));
    sliders(&c);
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}
void panel_color_register(void)
{
    panel_add(&(Panel){ .id = "color", .works = true, .title = "panel.color", .icon = "color", .home = HOME_RIGHT, .size = 256, .draw = draw });
}
