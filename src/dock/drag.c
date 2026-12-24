/* Dragging a tab: guides over the group under the mouse and at the edges of the
   workspace, a preview of the result, and the drop. */
#include "core/str.h"
#include "dock/dock_internal.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "platform/win.h"
#include "ui/ui.h"

#define VIEW 0xD7A6u
#define PAD 40.f
#define PADS 9

typedef struct { bool on, shown; u32 target; Side side; int index; Rect preview, pad; } Goal;

static bool dragging;
static char panel[64];
static float grab_x, grab_y;
static Goal pads[PADS];
static int npads;
static Goal goal;

static const char *const icons[] = { "dock-tab", "dock-left", "dock-right", "dock-top", "dock-bottom" };

void drag_begin(const char *p, Rect tab)
{
    dragging = true;
    str_copy(panel, sizeof panel, p);
    grab_x = in.x - tab.x0;
    grab_y = in.y - tab.y0;
    goal = (Goal){ 0 };
    npads = 0;
    ui_dirty_all();
}

bool drag_active(void) { return dragging; }
const char *drag_panel(void) { return panel; }

static Rect half(Rect r, Side s, float k)
{
    if (s == SIDE_LEFT) r.x1 = r.x0 + rect_w(r) * k;
    if (s == SIDE_RIGHT) r.x0 = r.x1 - rect_w(r) * k;
    if (s == SIDE_TOP) r.y1 = r.y0 + rect_h(r) * k;
    if (s == SIDE_BOTTOM) r.y0 = r.y1 - rect_h(r) * k;
    return rect_round(r);
}

static void pad(float cx, float cy, u32 target, Side side, Rect preview)
{
    if (npads == PADS) return;
    float s = dp(PAD);
    pads[npads++] = (Goal){ true, true, target, side, -1, preview, rect_round(rect(cx - s / 2, cy - s / 2, s, s)) };
}

static Node *under(Node *n)
{
    if (!n) return NULL;
    if (n->leaf) return rect_has(n->r, in.x, in.y) ? n : NULL;
    for (int i = 0; i < n->kid.n; i++) {
        Node *f = under(n->kid.v[i]);
        if (f) return f;
    }
    return NULL;
}

static void find_goal(Rect area)
{
    float m = dp(PAD) / 2 + dp(10), step = dp(PAD + 6);
    Node *at = NULL;
    bool floating = false;
    npads = 0;
    goal = (Goal){ 0 };
    for (int i = dock_tree.floats.n - 1; i >= 0 && !at; i--) at = under(dock_tree.floats.v[i].leaf);
    if (at) floating = true; else at = under(dock_tree.root);
    if (at && at->tab.n == 1 && !strcmp(at->tab.v[0], panel)) at = NULL;

    if (at && in.y < at->r.y0 + dp(TAB_H)) {
        Rect strip = at->r;
        strip.y1 = strip.y0 + dp(TAB_H);
        goal = (Goal){ true, false, at->id, SIDE_CENTER, dock_tab_slot(at, in.x), strip, { 0 } };
    }
    if (at) {
        Rect r = at->r;
        float cx = floorf((r.x0 + r.x1) / 2), cy = floorf((r.y0 + r.y1) / 2);
        pad(cx, cy, at->id, SIDE_CENTER, r);
        if (!floating) {
            pad(cx - step, cy, at->id, SIDE_LEFT, half(r, SIDE_LEFT, .5f));
            pad(cx + step, cy, at->id, SIDE_RIGHT, half(r, SIDE_RIGHT, .5f));
            pad(cx, cy - step, at->id, SIDE_TOP, half(r, SIDE_TOP, .5f));
            pad(cx, cy + step, at->id, SIDE_BOTTOM, half(r, SIDE_BOTTOM, .5f));
        }
    }
    float mx = floorf((area.x0 + area.x1) / 2), my = floorf((area.y0 + area.y1) / 2);
    if (!dock_tree.root) pad(mx, my, 0, SIDE_CENTER, area);
    else {
        pad(area.x0 + m, my, 0, SIDE_LEFT, half(area, SIDE_LEFT, .22f));
        pad(area.x1 - m, my, 0, SIDE_RIGHT, half(area, SIDE_RIGHT, .22f));
        pad(mx, area.y0 + m, 0, SIDE_TOP, half(area, SIDE_TOP, .28f));
        pad(mx, area.y1 - m, 0, SIDE_BOTTOM, half(area, SIDE_BOTTOM, .28f));
    }
    for (int i = npads - 1; i >= 0; i--) if (rect_has(pads[i].pad, in.x, in.y)) { goal = pads[i]; break; }
}

static void drop(Rect area)
{
    DockOp o = { .kind = goal.on ? OP_DROP : OP_DROP_FLOAT, .target = goal.target, .side = goal.side, .index = goal.index };
    str_copy(o.panel, sizeof o.panel, panel);
    if (goal.on && !goal.target && goal.side == SIDE_CENTER) o.side = SIDE_TOP;
    o.x = (in.x - grab_x - area.x0) / ui_scale();
    o.y = (in.y - grab_y - area.y0) / ui_scale();
    dock_queue(o);
}

void drag_update(Rect area)
{
    find_goal(area);
    if (ui_key_hit(VK_ESCAPE)) { dragging = false; ui_release(); }
    else if (in.released[MOUSE_LEFT] || !in.down[MOUSE_LEFT]) {
        if (in.released[MOUSE_LEFT]) drop(area);
        dragging = false;
    }
    if (!dragging) ui_dirty_all();
    ui_dirty(VIEW);
}

static void view(Rect r, void *user)
{
    (void)r;
    (void)user;
    if (goal.on) draw_rect(goal.preview, dp(10), color_alpha(theme.accent, .22f));
    for (int i = 0; i < npads; i++) {
        bool on = goal.on && goal.shown && goal.target == pads[i].target && goal.side == pads[i].side;
        draw_shadow(pads[i].pad, dp(10), dp(8));
        draw_rect(pads[i].pad, dp(10), on ? theme.accent : theme.popup);
        draw_icon(pads[i].pad, icons[pads[i].side], 20, on ? theme.on_accent : theme.text);
    }
    const Panel *p = panel_find(panel);
    const char *title = p ? tr(p->title) : panel;
    Rect g = rect(in.x + dp(14), in.y + dp(12), text_dp(FONT_STRONG, TEXT_BODY, title) + dp(48), dp(32));
    draw_shadow(g, dp(8), dp(10));
    draw_rect(g, dp(8), theme.popup);
    if (p) draw_icon(cut_left(&g, dp(34)), p->icon, 16, theme.accent);
    draw_text(g, ALIGN_LEFT, FONT_STRONG, TEXT_BODY, theme.text, title);
}

void dock_overlay(void)
{
    if (dragging) ui_view(VIEW, ui_window(), view, NULL);
}
