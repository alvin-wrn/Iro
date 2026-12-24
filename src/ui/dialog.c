#include "ui/dialog.h"
#include "core/str.h"
#include "i18n/lang.h"
#include "platform/win.h"
#include "ui/menu.h"
#include "ui/widgets.h"

#define VIEW 0x2E3Du

static struct { const char *title; float w, h; DialogFn fn; void *user; } now;

void dialog_open(const char *title, float w, float h, DialogFn fn, void *user)
{
    now.title = title;
    now.w = w;
    now.h = h;
    now.fn = fn;
    now.user = user;
    ui_set_focus(0);
    ui_dirty_all();
}

void dialog_close(void) { now.fn = NULL; ui_dirty_all(); }
bool dialog_is_open(void) { return now.fn != NULL; }

static void view(Rect r, void *user)
{
    (void)user;
    draw_rect(r, 0, 0x8C000000);
    float w = fmin2(dp(now.w), rect_w(r) - dp(24)), h = fmin2(dp(now.h), rect_h(r) - dp(24));
    Rect b = rect_round(rect((r.x0 + r.x1 - w) / 2, (r.y0 + r.y1 - h) / 2, w, h));
    draw_shadow(b, dp(6), dp(24));
    draw_rect(b, dp(6), theme.surface);
    Rect c = rect_inset(b, dp(16));
    char title[128];
    str_copy(title, sizeof title, tr(now.title));
    char *dots = strstr(title, "\xE2\x80\xA6");         /* those of its entry in the menu */
    if (dots) *dots = 0;
    draw_text(cut_top(&c, dp(20)), ALIGN_LEFT, FONT_STRONG, 14, theme.text, title);
    cut_top(&c, dp(12));
    now.fn(c, now.user);
}

void dialog_layout(void) { if (now.fn) ui_view(VIEW, ui_window(), view, NULL); }

Answer dialog_foot(Rect foot, const char *yes, bool can, const char *third)
{
    const char *no = tr("cancel");
    Answer a = DIALOG_STAY;
    if (button(ui_id("yes", 0), cut_right(&foot, fmax2(dp(76), button_width(yes))), yes, BUTTON_PRIMARY, can)) a = DIALOG_YES;
    cut_right(&foot, dp(6));
    if (button(ui_id("no", 0), cut_right(&foot, fmax2(dp(76), button_width(no))), no, BUTTON_PLAIN, true)) a = DIALOG_NO;
    if (third && button(ui_id("third", 0), cut_left(&foot, button_width(third)), third, BUTTON_PLAIN, true)) a = DIALOG_THIRD;
    if (ui_typing() || menu_is_open()) return a;
    if (can && ui_key_hit(VK_RETURN)) a = DIALOG_YES;
    if (ui_key_hit(VK_ESCAPE)) a = DIALOG_NO;
    return a;
}
