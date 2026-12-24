#include "canvas/guides.h"
#include "canvas/assist.h"
#include "canvas/snap.h"
#include "doc/edit.h"

#define COLOR 0xFF3FB6D9u       /* far from the colours of the interface and of most pictures */

static struct { bool on, vertical, made; int which; u32 gesture; double at; } drag;
static int over = -1;

const char *guides_text(const Project *p, double at)
{
    static char s[48];
    snprintf(s, sizeof s, "%.*f %s", unit_decimals(p->unit), at / unit_px(p->unit, p->dpi), unit_names[p->unit]);
    return s;
}

/* Out of the picture area a guide is not wanted. */
static bool outside(void) { return !rect_has(view_now.box, in.x, in.y); }

static void follow(const Canvas *c)
{
    double line;
    drag.at = floor((drag.vertical ? view_back_x(in.x) : view_back_y(in.y)) + .5);
    if (!in.alt) snap_value(c, drag.vertical, view_reach(assist.range), drag.made ? drag.which : -1, &drag.at, &line);
    if (drag.made && !outside()) edit_do((Edit){ .kind = EDIT_GUIDE_MOVE, .a = drag.which, .v = drag.at, .gesture = drag.gesture });
}

static void end(void)
{
    if (!drag.made && !outside()) edit_do((Edit){ .kind = EDIT_GUIDE_ADD, .b = drag.vertical, .v = drag.at });
    if (drag.made && outside()) edit_do((Edit){ .kind = EDIT_GUIDE_DELETE, .a = drag.which, .gesture = drag.gesture });
    drag.on = false;
}

bool guides_mouse(const Project *p, const Canvas *c, Rect top, Rect left, bool free, bool can_take)
{
    (void)p;
    static float lx, ly;
    if (drag.on) {
        ui_set_cursor(drag.vertical ? CURSOR_WE : CURSOR_NS);
        if (in.x != lx || in.y != ly) follow(c);
        lx = in.x;
        ly = in.y;
        if (!in.down[MOUSE_LEFT]) end();
        return true;
    }
    over = -1;
    if (!free) return false;
    for (int k = 0; k < 2; k++) {
        Rect r = k ? left : top;                /* from the top one come horizontal guides */
        if (rect_empty(r)) continue;
        Act a = ui_act(ui_id("ruler", k), r);
        if (a.hot) ui_set_cursor(k ? CURSOR_WE : CURSOR_NS);
        if (!a.pressed) { if (a.hot) return true; continue; }
        assist.guides = true;                   /* to pull one out is to want to see them */
        drag.on = true;
        drag.vertical = k == 1;
        drag.made = false;
        lx = ly = -1;
        return true;
    }
    if (!can_take || !assist.guides || assist.locked || !ui_over(view_now.box)) return false;
    float best = dp(4);
    for (int i = 0; i < c->guide.n; i++) {
        const Guide *g = &c->guide.v[i];
        float d = fabsf(g->vertical ? view_x(g->at) - in.x : view_y(g->at) - in.y);
        if (d <= best) { best = d; over = i; }
    }
    if (over < 0) return false;
    const Guide *g = &c->guide.v[over];
    ui_set_cursor(g->vertical ? CURSOR_WE : CURSOR_NS);
    if (ui_act(ui_id("guide", 0), view_now.box).pressed) {
        drag.on = drag.made = true;
        drag.vertical = g->vertical;
        drag.which = over;
        drag.at = g->at;
        drag.gesture = ui_gesture();
        lx = in.x;
        ly = in.y;
    }
    return true;
}

static void line(bool vertical, double at, u32 color)
{
    Rect b = view_now.box;
    float v = floorf(vertical ? view_x(at) : view_y(at));
    draw_rect(vertical ? (Rect){ v, b.y0, v + 1, b.y1 } : (Rect){ b.x0, v, b.x1, v + 1 }, 0, color);
}

void guides_draw(const Project *p, const Canvas *c)
{
    if (assist.guides)
        for (int i = 0; i < c->guide.n; i++) line(c->guide.v[i].vertical, c->guide.v[i].at, i == over || (drag.on && drag.made && drag.which == i) ? theme.accent : COLOR);
    SnapHold h = snap_hold();
    for (int k = 0; k < 2; k++) if (h.on[k]) line(k == 0, h.at[k], theme.accent);
    if (!drag.on) return;
    if (!drag.made) line(drag.vertical, drag.at, theme.accent);
    if (outside()) return;
    const char *s = guides_text(p, drag.at);
    Rect t = rect(in.x + dp(14), in.y + dp(14), text_dp(FONT_REGULAR, TEXT_SMALL, s) + dp(12), dp(20));
    draw_rect(t, dp(3), theme.popup);
    draw_text(t, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.text, s);
}
