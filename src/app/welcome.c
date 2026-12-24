/* The empty workspace: which windows to open. */
#include "app/app.h"
#include "dock/dock.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "ui/widgets.h"

#define VIEW 0x3E1Cu

static void view(Rect r, void *user)
{
    (void)user;
    draw_rect(r, dp(10), theme.surface);
    int n = panel_count();
    float w = dp(156), h = dp(92), gap = dp(10);
    int cols = iclamp((int)((rect_w(r) - dp(40) + gap) / (w + gap)), 1, 4), rows = (n + cols - 1) / cols;
    float gw = (float)cols * (w + gap) - gap, gh = (float)rows * (h + gap) - gap, total = dp(74) + gh + dp(62);
    float x = floorf((r.x0 + r.x1 - gw) / 2), y = fmax2(r.y0 + dp(12), floorf((r.y0 + r.y1 - total) / 2));
    draw_text((Rect){ r.x0, y, r.x1, y + dp(32) }, ALIGN_CENTER, FONT_STRONG, TEXT_TITLE, theme.text, tr("welcome.title"));
    draw_text((Rect){ r.x0, y + dp(32), r.x1, y + dp(56) }, ALIGN_CENTER, FONT_REGULAR, TEXT_BODY, theme.muted, tr("welcome.text"));
    y += dp(74);
    for (int i = 0; i < n; i++) {
        const Panel *p = panel_at(i);
        Rect c = rect(x + (float)(i % cols) * (w + gap), y + (float)(i / cols) * (h + gap), w, h);
        Act a = ui_act(ui_id(p->id, 0), c);
        draw_rect(c, dp(10), a.held ? theme.press : a.hot ? theme.hover : theme.raised);
        draw_icon((Rect){ c.x0, c.y0 + dp(14), c.x1, c.y0 + dp(50) }, p->icon, 26, theme.accent);
        draw_text((Rect){ c.x0 + dp(8), c.y0 + dp(54), c.x1 - dp(8), c.y1 - dp(12) }, ALIGN_CENTER, FONT_REGULAR, TEXT_BODY, theme.text, tr(p->title));
        if (a.clicked) dock_open(p->id);
    }
    y += gh + dp(24);
    const char *all = tr("welcome.all");
    float bw = button_width(all);
    if (button(ui_id("all", 0), rect(floorf((r.x0 + r.x1 - bw) / 2), y, bw, dp(36)), all, BUTTON_PRIMARY, true)) dock_default();
}

void welcome_layout(Rect r) { ui_view(VIEW, r, view, NULL); }
