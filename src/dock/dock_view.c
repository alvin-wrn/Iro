/* Groups of tabs on the screen, and the gaps between them, which can be dragged. */
#include "app/commands.h"
#include "core/str.h"
#include "dock/dock_internal.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "ui/ui.h"

#define BACK 0xDBA0u
#define GAP 5.f

static Rect area;
static char context[64];

Rect dock_area(void) { return area; }
const char *dock_context(void) { return context; }

/* ---- the background: only its gaps are visible ---- */

static void gaps(Node *n)
{
    static float last;
    if (n->leaf) return;
    for (int i = 0; i + 1 < n->kid.n; i++) {
        Rect a = n->kid.v[i]->r, b = n->kid.v[i + 1]->r;
        Rect g = n->column ? (Rect){ a.x0, a.y1, a.x1, b.y0 } : (Rect){ a.x1, a.y0, b.x0, a.y1 };
        Act act = ui_act(ui_id("gap", (int)n->id * 32 + i), g);
        float at = n->column ? in.y : in.x;
        if (act.pressed) last = at;
        if (act.held && at != last) {
            float before = n->column ? rect_h(a) : rect_w(a);
            tree_resize(n, i, at - last, ui_scale());
            tree_layout(&dock_tree, area, dp(GAP), ui_scale());
            Rect r = n->kid.v[i]->r;
            last += (n->column ? rect_h(r) : rect_w(r)) - before;   /* past the limit it waits for the mouse */
            ui_dirty_all();
        }
        if (act.hot || act.held) {
            ui_set_cursor(n->column ? CURSOR_NS : CURSOR_WE);
            draw_rect(n->column ? (Rect){ g.x0 + dp(12), g.y0 + dp(1), g.x1 - dp(12), g.y1 - dp(1) }
                                : (Rect){ g.x0 + dp(1), g.y0 + dp(12), g.x1 - dp(1), g.y1 - dp(12) }, dp(2), theme.accent);
        }
    }
    for (int i = 0; i < n->kid.n; i++) gaps(n->kid.v[i]);
}

static void back_view(Rect r, void *user)
{
    (void)user;
    draw_rect(r, 0, theme.window);
    if (dock_tree.root) gaps(dock_tree.root);
}

/* ---- a group ---- */

static float tab_width(const Node *n, int i)
{
    const Panel *p = panel_find(n->tab.v[i]);
    float w = text_dp(FONT_STRONG, TEXT_SMALL, p ? tr(p->title) : n->tab.v[i]) + dp(52);
    float room = (rect_w(n->r) - dp(8)) / (float)n->tab.n;
    return floorf(fmin2(w, room));
}

int dock_tab_slot(const Node *n, float x)
{
    float at = n->r.x0 + dp(4);
    for (int i = 0; i < n->tab.n; i++) {
        float w = tab_width(n, i);
        if (x < at + w / 2) return i;
        at += w;
    }
    return n->tab.n;
}

static void open_tab_menu(const char *panel)
{
    str_copy(context, sizeof context, panel);
    command_menu("tab", (Rect){ in.x, in.y, in.x, in.y });
}

static void tabs(Node *n, Rect strip)
{
    static float px, py;
    float x = strip.x0 + dp(4);
    for (int i = 0; i < n->tab.n; i++) {
        const char *id = n->tab.v[i];
        const Panel *p = panel_find(id);
        float w = tab_width(n, i);
        Rect t = rect(x, strip.y0 + dp(4), w - dp(2), rect_h(strip) - dp(6));
        x += w;
        bool on = n->active == i;
        Rect close = t;
        close.x0 = close.x1 - dp(22);
        bool wide = w > dp(70);
        u32 cid = ui_id("close", i);
        Act c = wide ? ui_act(cid, rect_inset(close, dp(3))) : (Act){ 0 };
        Act a = c.hot || c.held || c.clicked ? (Act){ 0 } : ui_act(ui_id("tab", i), t);
        bool over = ui_over(t);
        if (a.pressed) {
            px = in.x;
            py = in.y;
            DockOp o = { .kind = OP_ACTIVATE };
            str_copy(o.panel, sizeof o.panel, id);
            dock_queue(o);
        }
        if (a.held && !drag_active() && hypotf(in.x - px, in.y - py) > dp(6)) drag_begin(id, t);
        if (a.menu) open_tab_menu(id);
        if (c.clicked || (over && in.released[MOUSE_MIDDLE])) dock_close(id);

        if (on) draw_rect(t, dp(7), theme.raised);
        else if (over) draw_rect(t, dp(7), color_mix(theme.surface, theme.raised, .6f));
        Rect l = t;
        l.x0 += dp(4);
        draw_icon(cut_left(&l, dp(24)), p ? p->icon : "puzzle", 14, on ? theme.accent : theme.muted);
        if (wide) l.x1 = close.x0 + dp(2);
        const char *title = p ? tr(p->title) : id;
        bool named = rect_w(l) > dp(48) || text_dp(FONT_STRONG, TEXT_SMALL, title) <= rect_w(l);    /* two letters say less than the icon */
        if (named) draw_text(l, ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, on ? theme.text : theme.muted, title);
        else if (over) ui_tip(ui_id("name", i), t, title);
        if (wide && (on || over)) {
            if (c.hot) draw_rect(rect_inset(close, dp(3)), dp(5), theme.press);
            draw_icon(close, "close", 12, c.hot ? theme.text : theme.muted);
        }
    }
}

static void group_view(Rect r, void *user)
{
    Node *n = user;
    bool floating = tree_is_float(&dock_tree, n);
    Rect box = floating ? n->r : r, strip, all = box;
    if (floating) draw_shadow(box, dp(10), dp(14));
    draw_rect(box, dp(10), theme.surface);
    strip = cut_top(&box, dp(TAB_H));

    if (floating) {
        Float *f = NULL;
        for (int i = 0; i < dock_tree.floats.n; i++) if (dock_tree.floats.v[i].leaf == n) f = &dock_tree.floats.v[i];
        if (ui_over(all) && in.pressed[MOUSE_LEFT]) dock_queue((DockOp){ .kind = OP_RAISE, .target = n->id });
        static float lx, ly;
        Rect corner = { all.x1 - dp(16), all.y1 - dp(16), all.x1, all.y1 };
        Act size = ui_act(ui_id("size", 0), corner);
        if (size.pressed) { lx = in.x; ly = in.y; }
        if (size.held && (in.x != lx || in.y != ly)) {
            f->r.x1 = f->r.x0 + fmax2(180, rect_w(f->r) + (in.x - lx) / ui_scale());
            f->r.y1 = f->r.y0 + fmax2(120, rect_h(f->r) + (in.y - ly) / ui_scale());
            lx = in.x; ly = in.y;
            ui_dirty_all();
        }
        tabs(n, strip);
        Act move = ui_act(ui_id("move", 0), strip);     /* what the tabs leave free */
        if (move.pressed) { lx = in.x; ly = in.y; }
        if (move.held && (in.x != lx || in.y != ly)) {
            float dx = (in.x - lx) / ui_scale(), dy = (in.y - ly) / ui_scale();
            f->r = (Rect){ f->r.x0 + dx, f->r.y0 + dy, f->r.x1 + dx, f->r.y1 + dy };
            lx = in.x; ly = in.y;
            ui_dirty_all();
        }
        draw_icon(corner, "resize", 12, size.hot || size.held ? theme.accent : theme.press);
    } else tabs(n, strip);

    if (drag_active() && ui_active()) { drag_update(area); }
    if (!n->tab.n || rect_h(box) < 1) return;
    const Panel *p = panel_find(n->tab.v[n->active]);
    clip_push(box);
    if (p) p->draw(box, p->user);
    else draw_text(box, ALIGN_CENTER, FONT_REGULAR, TEXT_BODY, theme.muted, tr("dock.loading"));
    clip_pop();
}

static void add_views(Node *n)
{
    if (n->leaf) { ui_view(n->id, n->r, group_view, n); return; }
    for (int i = 0; i < n->kid.n; i++) add_views(n->kid.v[i]);
}

void dock_layout(Rect a)
{
    dock_apply();
    area = a;
    tree_layout(&dock_tree, a, dp(GAP), ui_scale());
    dock_tell_visible();
    ui_view(BACK, rect_inset(a, -dp(GAP)), back_view, NULL);
    if (dock_tree.root) add_views(dock_tree.root);
    for (int i = 0; i < dock_tree.floats.n; i++) {
        Node *n = dock_tree.floats.v[i].leaf;
        ui_view(n->id, rect_inset(n->r, -dp(14)), group_view, n);
    }
}
