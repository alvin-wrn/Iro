/* The line at the bottom: the project, what just happened, and who is drawing. */
#include "app/app.h"
#include "app/files.h"
#include "canvas/view.h"
#include "core/str.h"
#include "dock/dock.h"
#include "i18n/lang.h"
#include "platform/clock.h"
#include "render/device.h"
#include "ui/widgets.h"

#define VIEW 0x57A7u
#define STAYS 6.0               /* seconds */

static struct { char text[200]; bool bad; double until; } said;

void notice_say(const char *text, bool bad)
{
    str_copy(said.text, sizeof said.text, text);
    said.bad = bad;
    said.until = clock_now() + STAYS;
    ui_dirty(VIEW);
}

static void part(Rect *r, const char *s, u32 color)
{
    float w = text_dp(FONT_REGULAR, TEXT_SMALL, s);
    draw_text(cut_left(r, w + dp(16)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, color, s);
}

static void view(Rect r, void *user)
{
    static const char *const modes[] = { "render.auto", "render.dedicated", "render.integrated", "render.cpu" };
    (void)user;
    draw_rect(r, 0, theme.window);
    r = (Rect){ r.x0 + dp(10), r.y0, r.x1 - dp(10), r.y1 };
    char s[200];
    snprintf(s, sizeof s, "%s%s%s", tr(modes[device_active()]), device_name()[0] ? "  \xC2\xB7  " : "", device_name());
    Rect who = cut_right(&r, text_dp(FONT_REGULAR, TEXT_SMALL, s) + dp(20));
    Act a = ui_act(ui_id("who", 0), who);
    draw_icon(cut_left(&who, dp(16)), device_active() == MODE_CPU ? "cpu" : "gpu", 12, theme.accent);
    draw_text(who, ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, a.hot ? theme.text : theme.muted, s);
    if (a.hot) ui_tip(ui_id("who", 0), who, tr("status.renderer.tip"));
    if (a.clicked) dock_open("settings");

    const Project *p = project_current();
    const Canvas *c = project_canvas();
    if (c) {
        double k = unit_px(p->unit, p->dpi);
        snprintf(s, sizeof s, "%s%s", p->name, files_changed() ? " \xE2\x80\xA2" : "");
        part(&r, s, theme.text);
        if (p->unit == UNIT_PX) snprintf(s, sizeof s, "%d \xC3\x97 %d px", c->w, c->h);
        else snprintf(s, sizeof s, "%.4g \xC3\x97 %.4g %s  (%d \xC3\x97 %d px)", c->w / k, c->h / k, unit_names[p->unit], c->w, c->h);
        part(&r, s, theme.muted);
        snprintf(s, sizeof s, "%.4g %s", p->dpi, tr("dpi"));
        part(&r, s, theme.muted);
        char key[32];
        snprintf(key, sizeof key, "mode.%s", color_mode_ids[p->mode]);
        part(&r, tr(key), theme.muted);
        snprintf(s, sizeof s, "%.4g %%", (double)(view_now.zoom * 100));
        if (view_now.angle) { size_t n = strlen(s); snprintf(s + n, sizeof s - n, "   %g\xC2\xB0", (double)view_now.angle); }
        part(&r, s, theme.muted);
    }
    double left = said.until - clock_now();
    if (left <= 0) return;
    ui_wake_after(left + .01);
    part(&r, said.text, said.bad ? theme.danger : theme.accent);
}

void statusbar_layout(Rect r) { ui_view(VIEW, r, view, NULL); }
