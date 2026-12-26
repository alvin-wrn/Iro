/* The list of tools, and the properties of the one in use. */
#include "canvas/guides.h"
#include "i18n/lang.h"
#include "panels/fx_props.h"
#include "panels/guide_props.h"
#include "panels/live_props.h"
#include "panels/panel.h"
#include "panels/tie_props.h"
#include "tools/tool.h"
#include "ui/values.h"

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
    if (t != was) { if (was && cv && strcmp(t->id, "white")) fx_pick(cv, 0, -1); if (was) { ties.chosen = 0; if (t->family == TOOLS_IMAGE || t->family == TOOLS_VECTORS) ties.n = 0; } was = t; }
    int fx = fx_picked(cv), guide = guides_chosen(cv);
    const Relation *tie = tie_chosen(cv);
    u32 now = fx >= 0 ? canvas_layer(cv)->id * FX_MOST + (u32)fx + 1 : 0;
    if (now != seen) { if (now) { c.y0 += options_scroll.y; top = c.y0; options_scroll.y = 0; } seen = now; }
    if (fx >= 0) { cut_top(&c, fx_props(c, cv, fx)); cut_top(&c, dp(22)); }
    if (tie) { cut_top(&c, tie_props(c, project_current(), cv, tie)); cut_top(&c, dp(22)); }
    if (guide >= 0) { cut_top(&c, guide_props(c, project_current(), project_canvas(), guide)); cut_top(&c, dp(22)); }
    Rect head = cut_top(&c, dp(20));
    draw_icon(cut_left(&head, dp(20)), t->icon, 14, theme.accent);
    draw_text(head, ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, theme.text, tr(t->name));
    cut_top(&c, dp(6));
    if (t->options) c.y0 += t->options(c, t->user);
    else c.y0 += draw_paragraph(c, TEXT_SMALL, theme.muted, tr("tool.no.options"), true);
    if (cv && canvas_layer(cv)->live.of && section(&c, "live")) cut_top(&c, live_props(c, project_current(), cv, canvas_layer(cv)));
    scroll_end(ui_id("scroll", 0), view, &options_scroll, c.y0 - top);
}

static bool one(const Tool *t, Rect r)
{
    char tip[160], key[8] = "";
    if (t->key) snprintf(key, sizeof key, " (%c)", t->key);
    snprintf(tip, sizeof tip, "%s%s  \xC2\xB7  %s", tr(t->name), key, tr(tool_families[t->family]));
    return icon_button(ui_id(t->id, 0), r, t->icon, tip, t == tool_current());
}

/* What goes before a tool in a row, when it does not begin it. */
static float before(const Tool *was, const Tool *t)
{
    if (was && was->family != t->family) return dp(was->family == TOOLS_GUIDES ? 17 : 12);
    return t->apart ? dp(8) : 0;
}

static float tools_wants(void)
{
    float w = dp(6);
    for (int i = 0; i < tool_count(); i++) w += (i ? dp(2) + before(tool_at(i - 1), tool_at(i)) : 0) + dp(26);
    return w;
}

/* What is made for the picture and what only helps to place it are two different things: the tools of
   the guides go first, and a line says where they end. The bar goes on downwards, or to the right when it is
   wider than high; with room for them, the names of the families are written. */
static void draw_tools(Rect r, void *user)
{
    (void)user;
    bool across = rect_w(r) > rect_h(r);
    r = rect_inset(r, dp(3));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &tools_scroll);
    float s = dp(26), gap = dp(2), top = c.y0, x = c.x0, y = c.y0;
    int cols = imax(1, (int)((rect_w(c) + gap) / (s + gap)));
    bool named = !across && rect_w(c) >= dp(112);
    if (!across && cols == 1) x = floorf((c.x0 + c.x1 - s) / 2);
    float left = x;
    for (int i = 0, k = 0; i < tool_count(); i++) {
        const Tool *t = tool_at(i), *was = i ? tool_at(i - 1) : NULL;
        bool other = !was || was->family != t->family, line = was && other && was->family == TOOLS_GUIDES;
        if (across) {
            float room = was ? before(was, t) : 0;
            if (x + room + s > c.x1 && x > left) { x = left; y += s + gap; room = 0; }
            if (line && room > 0) draw_rect((Rect){ x + dp(7), y + dp(3), x + dp(8.5f), y + s - dp(3) }, 0, theme.muted);
            x += room;
            if (one(t, rect(x, y, s, s))) tool_choose(t->id);
            x += s + gap;
            continue;
        }
        if (was && (other || (t->apart && cols == 1))) {        /* a new row */
            if (k % cols) y += s + gap;
            k = 0;
            if (line) { draw_rect((Rect){ c.x0 + dp(2), y + dp(6), c.x1 - dp(2), y + dp(7.5f) }, 0, theme.muted); y += dp(15); }
            else y += dp(other ? 10 : 6);
        }
        if (other && named) { draw_text((Rect){ c.x0 + dp(4), y, c.x1, y + dp(18) }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(tool_families[t->family])); y += dp(20); }
        if (one(t, rect(left + (float)(k % cols) * (s + gap), y, s, s))) tool_choose(t->id);
        if (++k % cols == 0) y += s + gap;
        if (i == tool_count() - 1 && k % cols) y += s + gap;
    }
    scroll_end(ui_id("scroll", 0), view, &tools_scroll, y + (across ? s : -gap) - top);
}
void panel_tool_options_register(void)
{
    panel_add(&(Panel){ .id = "tool-options", .works = true, .title = "panel.options", .icon = "sliders", .home = HOME_RIGHT, .size = 256, .draw = draw_options });
}

void panel_tools_register(void)
{
    panel_add(&(Panel){ .id = "tools", .works = true, .title = "panel.tools", .icon = "tools", .home = HOME_LEFT, .size = 32, .bar = true, .plain = true, .wants = tools_wants, .draw = draw_tools });
}
