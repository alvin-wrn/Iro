/* Groups of tabs on the screen, and the gaps between them, which can be dragged. */
#include "app/commands.h"
#include "core/str.h"
#include "dock/dock_internal.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "ui/ui.h"

#define BACK 0xDBA0u
#define GAP 3.f
#define ROUND 4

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
            draw_rect(g, 0, theme.accent);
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

/* What moves the whole group; a narrow one is all tab. */
static float grip_width(const Node *n) { return rect_w(n->r) >= dp(120) ? dp(20) : 0; }

static float title_width(const Node *n, int i)
{
    const Panel *p = panel_find(n->tab.v[i]);
    return text_dp(FONT_STRONG, TEXT_SMALL, p ? tr(p->title) : n->tab.v[i]) + dp(34);
}

/* Beside its panel a tab is only its icon when, with its name, the panel would not have what it wants. */
static bool brief(const Node *n)
{
    const Panel *p = n->tab.n ? panel_find(n->tab.v[n->active]) : NULL;
    if (!p || !p->wants || !dock_beside(n)) return false;
    float w = grip_width(n);
    for (int i = 0; i < n->tab.n; i++) w += title_width(n, i);
    return w + p->wants() > rect_w(n->r);
}

static float tab_width(const Node *n, int i)
{
    float w = brief(n) ? dp(30) : title_width(n, i);
    float room = (rect_w(n->r) - grip_width(n)) / (float)n->tab.n;
    return floorf(fmin2(w, room));
}

bool dock_bare(const Node *n)
{
    const Panel *p = n->tab.n == 1 ? panel_find(n->tab.v[0]) : NULL;
    return p && p->plain && !tree_is_float(&dock_tree, n);
}

bool dock_beside(const Node *n) { return rect_h(n->r) < dp(84) && rect_w(n->r) > 5 * rect_h(n->r) && !tree_is_float(&dock_tree, n); }

Rect dock_strip(const Node *n)
{
    Rect r = n->r;
    if (dock_bare(n)) return (Rect){ r.x0, r.y0, r.x1, r.y0 };
    if (!dock_beside(n)) return cut_top(&r, dp(TAB_H));
    float w = grip_width(n);
    for (int i = 0; i < n->tab.n; i++) w += tab_width(n, i);
    return cut_left(&r, w);
}

int dock_tab_slot(const Node *n, float x)
{
    float at = n->r.x0;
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
    float x = strip.x0;
    for (int i = 0; i < n->tab.n; i++) {
        const char *id = n->tab.v[i];
        const Panel *p = panel_find(id);
        float w = tab_width(n, i);
        Rect t = rect(x, strip.y0, w, rect_h(strip));
        x += w;
        bool on = n->active == i;
        Rect close = t;
        close.x0 = close.x1 - dp(20);
        bool wide = w > dp(56);
        u32 cid = ui_id("close", i);
        Act c = wide ? ui_act(cid, close) : (Act){ 0 };
        Act a = c.hot || c.held || c.clicked ? (Act){ 0 } : ui_act(ui_id("tab", i), t);
        bool over = ui_over(t);
        if (a.pressed) {
            px = in.x;
            py = in.y;
            DockOp o = { .kind = OP_ACTIVATE };
            str_copy(o.panel, sizeof o.panel, id);
            dock_queue(o);
        }
        if (a.held && !drag_active() && hypotf(in.x - px, in.y - py) > dp(6)) drag_begin(id, t, in.shift);
        if (a.menu) open_tab_menu(id);
        if (c.clicked || (over && in.released[MOUSE_MIDDLE])) dock_close(id);

        /* the one in front is of the same colour as its panel, and joins it */
        if (on || over) {
            u32 bg = on ? theme.surface : color_mix(theme.window, theme.surface, .75f);
            draw_rect(t, dp(ROUND), bg);
            if (!dock_beside(n)) draw_rect((Rect){ t.x0, t.y1 - dp(ROUND), t.x1, t.y1 }, 0, bg);
        }
        const char *title = p ? tr(p->title) : id;
        Rect l = { t.x0 + dp(9), t.y0, wide ? close.x0 : t.x1 - dp(4), t.y1 };
        if (rect_w(l) > dp(40) || text_dp(FONT_STRONG, TEXT_SMALL, title) <= rect_w(l))
            draw_text(l, ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, on ? theme.text : theme.muted, title);
        else {                                          /* two letters say less than the icon */
            draw_icon(t, p ? p->icon : "puzzle", 14, on ? theme.accent : theme.muted);
            if (over) ui_tip(ui_id("name", i), t, title);
        }
        if (wide && over) draw_icon(close, "close", 10, c.hot ? theme.text : theme.muted);
    }
}

/* From the grip, or from what the tabs leave free. */
static void grip(Node *n, Rect strip, bool floating)
{
    static float px, py;
    if (grip_width(n) <= 0 || !n->tab.n) return;
    Rect g = cut_right(&strip, grip_width(n));
    for (int i = 0; i < n->tab.n; i++) strip.x0 += tab_width(n, i);
    Act a = ui_act(ui_id("grip", 0), g), rest = floating ? (Act){ 0 } : ui_act(ui_id("free", 0), strip);
    if (a.pressed || rest.pressed) { px = in.x; py = in.y; }
    if ((a.held || rest.held) && !drag_active() && hypotf(in.x - px, in.y - py) > dp(6)) drag_begin(n->tab.v[n->active], strip, true);
    if (a.menu || rest.menu) open_tab_menu(n->tab.v[n->active]);
    if (a.hot && !drag_active()) { ui_set_cursor(CURSOR_MOVE); ui_tip(ui_id("grip", 0), g, tr("dock.group.tip")); }
    draw_icon(g, "grip", 14, a.hot || a.held ? theme.accent : color_alpha(theme.muted, .55f));
}

/* A panel without a tab. A bar has its grip at the beginning, always there; over any other it shows itself in
   its corner when the mouse comes near the edge, and what it covers does not answer meanwhile. */
static void bare_view(Rect box, Node *n)
{
    static float px, py;
    const Panel *p = panel_find(n->tab.v[0]);
    bool across = rect_w(box) > rect_h(box);
    draw_rect(box, dp(ROUND), theme.surface);
    Rect g = p->bar ? across ? cut_left(&box, dp(12)) : cut_top(&box, dp(12)) : rect(box.x1 - dp(26), box.y0, dp(26), dp(18));
    Rect edge = { box.x0, box.y0, box.x1, box.y0 + dp(28) };
    Act a = ui_act(ui_id("bare", 0), g);
    if (a.pressed) { px = in.x; py = in.y; }
    if (a.held && !drag_active() && hypotf(in.x - px, in.y - py) > dp(6)) drag_begin(p->id, g, false);
    if (a.menu) open_tab_menu(p->id);
    if (drag_active() && ui_active()) drag_update(area);

    bool pressed[COUNT(in.pressed)], released[COUNT(in.released)], mine = a.hot || a.held || a.clicked;
    memcpy(pressed, in.pressed, sizeof pressed);
    memcpy(released, in.released, sizeof released);
    if (mine) { memset(in.pressed, 0, sizeof in.pressed); memset(in.released, 0, sizeof in.released); }
    clip_push(box);
    p->draw(box, p->user);
    clip_pop();
    memcpy(in.pressed, pressed, sizeof pressed);
    memcpy(in.released, released, sizeof released);

    if (a.hot && !drag_active()) {
        char tip[160];
        snprintf(tip, sizeof tip, "%s  \xC2\xB7  %s", tr(p->title), tr("dock.bare.tip"));
        ui_set_cursor(CURSOR_MOVE);
        ui_tip(ui_id("bare", 0), g, tip);
    }
    u32 ink = mine ? theme.accent : color_alpha(theme.muted, .55f);
    if (p->bar) {
        float cx = floorf((g.x0 + g.x1) / 2), cy = floorf((g.y0 + g.y1) / 2), d = dp(1.2f), step = dp(5);
        for (int i = -1; i <= 1; i++) {
            float x = across ? cx : cx + (float)i * step, y = across ? cy + (float)i * step : cy;
            draw_rect((Rect){ x - d, y - d, x + d, y + d }, d, ink);
        }
    } else if (a.held || (ui_over(edge) && !ui_active())) {
        draw_rect(g, dp(ROUND), theme.popup);
        draw_icon(g, "grip", 14, mine ? theme.accent : theme.muted);
    }
}

static void group_view(Rect r, void *user)
{
    Node *n = user;
    if (dock_bare(n)) { bare_view(r, n); return; }
    bool floating = tree_is_float(&dock_tree, n);
    Rect box = floating ? n->r : r, strip = dock_strip(n), all = box;
    bool beside = dock_beside(n);
    if (floating) draw_shadow(box, dp(ROUND), dp(14));
    if (beside) box.x0 = strip.x1; else box.y0 = strip.y1;
    if (floating) draw_rect(all, dp(ROUND), color_mix(theme.window, theme.surface, .4f));
    if (beside) {                       /* all of it is one strip, with its tab at the beginning */
        draw_rect(all, dp(ROUND), n->tab.n > 1 ? color_mix(theme.window, theme.surface, .5f) : theme.surface);
        draw_rect((Rect){ box.x0, box.y0, box.x1 - dp(ROUND), box.y1 }, 0, theme.surface);
        draw_rect(box, dp(ROUND), theme.surface);
    } else {
        draw_rect(box, dp(ROUND), theme.surface);
        draw_rect((Rect){ box.x0, box.y0, box.x1, fmin2(box.y1, box.y0 + dp(ROUND)) }, 0, theme.surface);
    }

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
        grip(n, strip, true);
        Act move = ui_act(ui_id("move", 0), strip);     /* what the tabs leave free */
        if (move.pressed) { lx = in.x; ly = in.y; }
        if (move.held && (in.x != lx || in.y != ly)) {
            float dx = (in.x - lx) / ui_scale(), dy = (in.y - ly) / ui_scale();
            f->r = (Rect){ f->r.x0 + dx, f->r.y0 + dy, f->r.x1 + dx, f->r.y1 + dy };
            lx = in.x; ly = in.y;
            ui_dirty_all();
        }
        draw_icon(corner, "resize", 12, size.hot || size.held ? theme.accent : theme.press);
    } else { tabs(n, strip); grip(n, strip, false); }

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
    dock_work();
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
