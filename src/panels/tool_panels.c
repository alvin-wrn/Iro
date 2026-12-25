/* The list of tools, and the properties of the one in use. */
#include "canvas/guides.h"
#include "i18n/lang.h"
#include "panels/fx_props.h"
#include "panels/guide_props.h"
#include "panels/panel.h"
#include "tools/tool.h"
#include "ui/widgets.h"

static Scroll options_scroll, tools_scroll;

static void draw_options(Rect r, void *user)
{
    (void)user;
    const Tool *t = tool_current();
    r = rect_inset(r, dp(8));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &options_scroll);
    float top = c.y0;
    static const Tool *was;
    static u32 seen;
    const Canvas *cv = project_canvas();
    /* to take another tool is to be done with the effect, but for the one that sets its white */
    if (t != was) { if (was && cv && strcmp(t->id, "white")) fx_pick(cv, 0, -1); was = t; }
    int fx = fx_picked(cv), guide = guides_chosen(cv);
    u32 now = fx >= 0 ? canvas_layer(cv)->id * FX_MOST + (u32)fx + 1 : 0;
    if (now != seen) { if (now) { c.y0 += options_scroll.y; top = c.y0; options_scroll.y = 0; } seen = now; }
    if (fx >= 0) { cut_top(&c, fx_props(c, cv, fx)); cut_top(&c, dp(14)); }
    if (guide >= 0) { cut_top(&c, guide_props(c, project_current(), project_canvas(), guide)); cut_top(&c, dp(14)); }
    Rect head = cut_top(&c, dp(20));
    draw_icon(cut_left(&head, dp(20)), t->icon, 14, theme.accent);
    draw_text(head, ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, theme.text, tr(t->name));
    cut_top(&c, dp(2));
    if (t->family == TOOLS_GUIDES) cut_top(&c, draw_paragraph(c, TEXT_SMALL, theme.muted, tr("tools.guides.hint"), true));
    cut_top(&c, dp(4));
    if (t->options) c.y0 += t->options(c, t->user);
    else c.y0 += draw_paragraph(c, TEXT_SMALL, theme.muted, tr("tool.no.options"), true);
    scroll_end(ui_id("scroll", 0), view, &options_scroll, c.y0 - top);
}

/* Each family by itself, and those of the guides on another tone: what they do is not in the
   finished picture. With room for it, each one says its name. */
static void draw_tools(Rect r, void *user)
{
    (void)user;
    r = rect_inset(r, dp(5));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &tools_scroll);
    float s = dp(28), gap = dp(2), apart = dp(10), top = c.y0, y = top;
    int cols = imax(1, (int)((rect_w(c) + gap) / (s + gap)));
    bool named = rect_w(c) >= dp(112);
    for (int i = 0, n; i < tool_count(); i += n) {
        ToolFamily f = tool_at(i)->family;
        for (n = 1; i + n < tool_count() && tool_at(i + n)->family == f; n++) { }
        float h = (named ? dp(20) : 0) + (float)((n + cols - 1) / cols) * (s + gap) - gap;
        if (i) y += apart;
        if (f == TOOLS_GUIDES) draw_rect((Rect){ c.x0 - dp(3), y - dp(3), c.x1 + dp(3), y + h + dp(3) }, dp(4), theme.raised);
        if (named) { draw_text((Rect){ c.x0 + dp(4), y, c.x1, y + dp(18) }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(tool_families[f])); y += dp(20); }
        for (int k = 0; k < n; k++) {
            const Tool *t = tool_at(i + k);
            char tip[160], key[8] = "";
            if (t->key) snprintf(key, sizeof key, " (%c)", t->key);
            snprintf(tip, sizeof tip, "%s%s  \xC2\xB7  %s", tr(t->name), key, tr(tool_families[f]));
            if (icon_button(ui_id(t->id, 0), rect(c.x0 + (float)(k % cols) * (s + gap), y + (float)(k / cols) * (s + gap), s, s), t->icon, tip, t == tool_current()))
                tool_choose(t->id);
        }
        y += (float)((n + cols - 1) / cols) * (s + gap) - gap;
    }
    scroll_end(ui_id("scroll", 0), view, &tools_scroll, y + dp(3) - top);
}

void panel_tool_options_register(void)
{
    panel_add(&(Panel){ .id = "tool-options", .works = true, .title = "panel.options", .icon = "sliders", .home = HOME_RIGHT, .size = 256, .draw = draw_options });
}

void panel_tools_register(void)
{
    panel_add(&(Panel){ .id = "tools", .works = true, .title = "panel.tools", .icon = "tools", .home = HOME_LEFT, .size = 38, .draw = draw_tools });
}
