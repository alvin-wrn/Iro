/* The line at the bottom: the picture, and who is drawing. */
#include "app/app.h"
#include "doc/document.h"
#include "dock/dock.h"
#include "i18n/lang.h"
#include "panels/canvas.h"
#include "render/device.h"
#include "ui/widgets.h"

#define VIEW 0x57A7u

static void view(Rect r, void *user)
{
    static const char *const modes[] = { "render.auto", "render.dedicated", "render.integrated", "render.cpu" };
    (void)user;
    draw_rect(r, 0, theme.window);
    r = (Rect){ r.x0 + dp(14), r.y0, r.x1 - dp(14), r.y1 };
    const Doc *d = doc_current();
    char s[160];
    const char *mode = tr(modes[device_active()]);
    snprintf(s, sizeof s, "%s%s%s", mode, device_name()[0] ? "  \xC2\xB7  " : "", device_name());
    float w = text_dp(FONT_REGULAR, TEXT_SMALL, s) + dp(24);
    Rect who = cut_right(&r, w);
    Act a = ui_act(ui_id("who", 0), who);
    draw_icon(cut_left(&who, dp(20)), device_active() == MODE_CPU ? "cpu" : "gpu", 14, theme.accent);
    draw_text(who, ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, a.hot ? theme.text : theme.muted, s);
    if (a.hot) ui_tip(ui_id("who", 0), who, tr("status.renderer.tip"));
    if (a.clicked) dock_open("settings");
    if (!d) return;
    snprintf(s, sizeof s, "%d \xC3\x97 %d px   \xC2\xB7   %.4g %%", d->w, d->h, (double)(canvas_scale() * 100));
    draw_text(r, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
}

void statusbar_layout(Rect r) { ui_view(VIEW, r, view, NULL); }
