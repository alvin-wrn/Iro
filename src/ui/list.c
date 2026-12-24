#include "ui/list.h"
#include "core/str.h"
#include "ui/widgets.h"

Act list_row(List *l, u32 item, Rect r, Rect hit, bool on)
{
    Act a = ui_act(ui_id("row", (int)item), hit);
    if (a.pressed) { l->held = item; l->dragging = false; l->px = in.x; l->py = in.y; }
    if (a.held && l->held == item && fabsf(in.y - l->py) > dp(5)) l->dragging = true;
    bool moving = l->dragging && l->held == item;
    if (on || a.hot || moving) draw_rect(r, dp(3), on ? theme.press : moving ? theme.hover : theme.raised);
    return a;
}

bool list_moved(List *l, Rect first, float step, int n, u32 *item, int *slot)
{
    if (!l->dragging) return false;
    int at = iclamp((int)floorf((in.y - first.y0) / step + .5f), 0, n);
    float y = floorf(first.y0 + (float)at * step - dp(1));
    draw_rect((Rect){ first.x0, y, first.x1, y + dp(2) }, 0, theme.accent);
    ui_set_cursor(CURSOR_NS);
    if (in.down[MOUSE_LEFT]) return false;
    l->dragging = false;
    ui_dirty_all();
    *item = l->held;
    *slot = at;
    return true;
}

void list_rename(List *l, u32 item, const char *name)
{
    l->renaming = item;
    text_field_begin(ui_id("rename", (int)item), name);
}

bool list_name(List *l, u32 item, Rect r, char *name, size_t cap, u32 color, bool strong)
{
    u32 id = ui_id("rename", (int)item);
    if (l->renaming != item) { draw_text(r, ALIGN_LEFT, strong ? FONT_STRONG : FONT_REGULAR, TEXT_SMALL, color, name); return false; }
    float cy = floorf((r.y0 + r.y1) / 2);
    char was[128];
    str_copy(was, sizeof was, name);
    bool done = text_field(id, (Rect){ r.x0 - dp(7), cy - dp(10), r.x1, cy + dp(10) }, name, cap, ALIGN_LEFT);
    if (!text_field_open(id)) l->renaming = 0;
    return done && name[0] && strcmp(was, name);
}
