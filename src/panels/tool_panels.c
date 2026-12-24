/* The list of tools, and the properties of the one in use. */
#include "i18n/lang.h"
#include "panels/panel.h"
#include "tools/tool.h"
#include "ui/widgets.h"

static Scroll options_scroll, tools_scroll;

static void draw_options(Rect r, void *user)
{
    (void)user;
    const Tool *t = tool_current();
    r = rect_inset(r, dp(12));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &options_scroll);
    float top = c.y0;
    Rect head = cut_top(&c, dp(30));
    draw_icon(cut_left(&head, dp(26)), t->icon, 18, theme.accent);
    draw_text(head, ALIGN_LEFT, FONT_STRONG, TEXT_BODY, theme.text, tr(t->name));
    cut_top(&c, dp(8));
    if (t->options) c.y0 += t->options(c, t->user);
    else c.y0 += draw_paragraph(c, TEXT_BODY, theme.muted, tr("tool.no.options"), true);
    scroll_end(ui_id("scroll", 0), view, &options_scroll, c.y0 - top);
}

static void draw_tools(Rect r, void *user)
{
    (void)user;
    r = rect_inset(r, dp(8));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &tools_scroll);
    float s = dp(36), gap = dp(4), top = c.y0;
    int cols = imax(1, (int)((rect_w(c) + gap) / (s + gap)));
    for (int i = 0; i < tool_count(); i++) {
        const Tool *t = tool_at(i);
        char tip[96];
        snprintf(tip, sizeof tip, t->key ? "%s (%c)" : "%s", tr(t->name), t->key);
        if (icon_button(ui_id(t->id, 0), rect(c.x0 + (float)(i % cols) * (s + gap), c.y0 + (float)(i / cols) * (s + gap), s, s), t->icon, tip, t == tool_current()))
            tool_choose(t->id);
    }
    scroll_end(ui_id("scroll", 0), view, &tools_scroll, c.y0 - top + (float)((tool_count() + cols - 1) / cols) * (s + gap));
}

void panel_tool_options_register(void)
{
    panel_add(&(Panel){ .id = "tool-options", .title = "panel.options", .icon = "sliders", .home = HOME_RIGHT, .size = 280, .draw = draw_options });
}

void panel_tools_register(void)
{
    panel_add(&(Panel){ .id = "tools", .title = "panel.tools", .icon = "tools", .home = HOME_LEFT, .size = 96, .draw = draw_tools });
}
