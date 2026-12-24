/* New canvas: size and paper. */
#include "app/app.h"
#include "i18n/lang.h"
#include "panels/canvas.h"
#include "platform/win.h"
#include "tools/color.h"
#include "ui/widgets.h"

#define VIEW 0x2E3Du
#define W 420.f
#define H 330.f
#define MOST 16384

static bool open;
static char width[12] = "1920", height[12] = "1080";
static int preset, paper;

static const struct { const char *name; int w, h; } presets[] = {
    { "HD", 1920, 1080 }, { "4K", 3840, 2160 }, { "A4", 2480, 3508 }, { "1:1", 2048, 2048 },
};

void new_dialog_open(void) { open = true; ui_dirty_all(); }
bool new_dialog_is_open(void) { return open; }

static void view(Rect r, void *user)
{
    (void)user;
    ui_act(ui_id("shade", 0), (Rect){ 0, 0, 0, 0 });
    draw_rect(r, 0, 0x99000000);
    Rect b = rect_round(rect((r.x0 + r.x1 - dp(W)) / 2, (r.y0 + r.y1 - dp(H)) / 2, dp(W), dp(H)));
    draw_shadow(b, dp(14), dp(24));
    draw_rect(b, dp(14), theme.popup);
    Rect c = rect_inset(b, dp(24));
    draw_text(cut_top(&c, dp(28)), ALIGN_LEFT, FONT_STRONG, 18, theme.text, tr("canvas.new"));
    cut_top(&c, dp(14));
    const char *names[COUNT(presets)];
    for (int i = 0; i < COUNT(presets); i++) names[i] = presets[i].name;
    if (segments(ui_id("preset", 0), cut_top(&c, dp(32)), names, COUNT(presets), &preset, 0)) {
        snprintf(width, sizeof width, "%d", presets[preset].w);
        snprintf(height, sizeof height, "%d", presets[preset].h);
    }
    cut_top(&c, dp(16));
    Rect names_r = cut_top(&c, dp(20)), fields = cut_top(&c, dp(32));
    float half = floorf((rect_w(fields) - dp(12)) / 2);
    draw_text(names_r, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("canvas.width"));
    draw_text((Rect){ names_r.x0 + half + dp(12), names_r.y0, names_r.x1, names_r.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("canvas.height"));
    bool typed = text_field(ui_id("w", 0), cut_left(&fields, half), width, sizeof width, ALIGN_LEFT);
    cut_left(&fields, dp(12));
    typed |= text_field(ui_id("h", 0), fields, height, sizeof height, ALIGN_LEFT);
    int w = atoi(width), h = atoi(height);
    if (typed) {
        w = iclamp(w, 1, MOST);
        h = iclamp(h, 1, MOST);
        snprintf(width, sizeof width, "%d", w);
        snprintf(height, sizeof height, "%d", h);
        preset = -1;
        for (int i = 0; i < COUNT(presets); i++) if (presets[i].w == w && presets[i].h == h) preset = i;
    }
    cut_top(&c, dp(16));
    const char *papers[] = { tr("canvas.white"), tr("canvas.transparent"), tr("canvas.color") };
    segments(ui_id("paper", 0), cut_top(&c, dp(32)), papers, 3, &paper, 0);
    Rect foot = cut_bottom(&c, dp(34));
    const char *ok = tr("canvas.create"), *no = tr("cancel");
    bool yes = button(ui_id("ok", 0), cut_right(&foot, button_width(ok)), ok, BUTTON_PRIMARY, w > 0 && h > 0);
    cut_right(&foot, dp(8));
    bool cancel = button(ui_id("no", 0), cut_right(&foot, button_width(no)), no, BUTTON_QUIET, true);
    if (!typed && !ui_typing()) {
        yes |= ui_key_hit(VK_RETURN);
        cancel |= ui_key_hit(VK_ESCAPE);
    }
    if (yes && w > 0 && h > 0) {
        canvas_new(iclamp(w, 1, MOST), iclamp(h, 1, MOST), paper == 0 ? 0xFFFFFFFF : paper == 1 ? 0 : color_rgb());
        open = false;
    }
    if (cancel) open = false;
    if (!open) ui_dirty_all();
}

void new_dialog_layout(void) { if (open) ui_view(VIEW, ui_window(), view, NULL); }
