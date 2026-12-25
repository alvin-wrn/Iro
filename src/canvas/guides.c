#include "canvas/guides.h"
#include "canvas/assist.h"
#include "canvas/snap.h"
#include "canvas/ties.h"
#include "doc/edit.h"

#define COLOR 0xFF3FB6D9u       /* far from the colours of the interface and of most pictures */
#define ARM 64.f                /* from the point of a line to what turns it, in dp */

/* made: it is in the document already, and it is number `which`. */
static struct { bool on, made, moved, more; int which; u32 gesture; GuidePart part; Guide from, now; double x, y; float sx, sy; } drag;
static int over = -1;
static GuidePart over_part;

const char *guides_text(const Project *p, double at)
{
    static char s[48];
    snprintf(s, sizeof s, "%.*f %s", unit_decimals(p->unit), at / unit_px(p->unit, p->dpi), unit_names[p->unit]);
    return s;
}

/* Out of the picture area a guide is not wanted, unless it is its size that goes there. */
static bool thrown(void)
{
    bool place = drag.now.shape == GUIDE_STRAIGHT || drag.part == PART_MIDDLE || (drag.now.shape == GUIDE_ANGLED && drag.part == PART_BODY);
    return place && !rect_has(view_now.box, in.x, in.y);
}

/* ---- following the mouse ---- */

/* Shift: every 15 degrees. The magnet: also there, but only when it is near. */
static double tidy_angle(double a)
{
    double step = floor(a / 15 + .5) * 15;
    if (in.shift || (assist.snap && !in.alt && fabs(a - step) < 1.5)) return step;
    return floor(a * 10 + .5) / 10;
}

static double between(double from, double to)
{
    double a = fmod(to - from, 360);
    return a <= 0 ? a + 360 : a;
}

static void follow(const Project *p, const Canvas *c)
{
    Guide g = drag.from;
    float mx = view_back_x(in.x), my = view_back_y(in.y);
    double x = mx, y = my, line, aspect = p->aspect;
    bool magnet = !in.alt, turning = drag.part == PART_TURN || drag.part == PART_FROM || drag.part == PART_TO;
    if (hypotf(in.x - drag.sx, in.y - drag.sy) >= dp(3)) drag.moved = true;
    if (!drag.moved) return;
    snap_ignore(drag.made ? drag.which : -1);
    if (g.shape == GUIDE_STRAIGHT) {
        g.at = floor((g.vertical ? x : y) + .5);
        if (magnet) snap_value(c, g.vertical, view_reach(assist.range), drag.made ? drag.which : -1, &g.at, &line);
    } else if (turning) {
        double a = tidy_angle(guide_angle_to(g.x, g.y, aspect, x, y));
        if (drag.part == PART_TURN) g.angle = a;
        else if (drag.part == PART_TO) g.sweep = between(g.angle, a);
        else { g.sweep = between(a, g.angle + g.sweep); g.angle = a; }
    } else {
        if (magnet) snap_point(c, view_reach(assist.range), &mx, &my);
        bool held = mx != view_back_x(in.x) || my != view_back_y(in.y);
        x = held ? mx : floor(x + .5);
        y = held ? my : floor(y + .5);
        if (g.shape == GUIDE_ARC && drag.part == PART_BODY) {
            double r = hypot((x - g.x) * aspect, y - g.y);
            g.radius = fmax(1, held ? r : floor(r + .5));
            /* a new arc opens towards the mouse */
            if (!drag.made && g.sweep < 360) g.angle = tidy_angle(guide_angle_to(g.x, g.y, aspect, x, y)) - g.sweep / 2;
        } else if (drag.part == PART_MIDDLE) { g.x = x; g.y = y; }
        else { g.x += x - drag.x; g.y += y - drag.y; }
    }
    snap_ignore(-1);
    if (!guide_tidy(&g)) return;
    drag.now = g;
    if (drag.made && !thrown()) edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = drag.which, .guide = g, .gesture = drag.gesture });
}

static void end(void)
{
    bool out = thrown(), asked = drag.moved || drag.now.shape != GUIDE_STRAIGHT;
    if (!drag.made && !out && asked) edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = -1, .guide = drag.now });
    if (drag.made && out) edit_do((Edit){ .kind = EDIT_GUIDE_DELETE, .a = drag.which, .gesture = drag.gesture });
    if (drag.made && !drag.moved) ties_pick((End){ .kind = END_GUIDE, .id = drag.from.id }, drag.more);
    drag.on = false;
    snap_release();
}

static void hold(Guide g, GuidePart part, int which)
{
    memset(&drag, 0, sizeof drag);
    drag.on = true;
    drag.made = which >= 0;
    drag.which = which;
    drag.more = in.shift || in.ctrl;
    drag.part = part;
    drag.from = drag.now = g;
    drag.x = view_back_x(in.x);
    drag.y = view_back_y(in.y);
    drag.sx = in.x;
    drag.sy = in.y;
    drag.gesture = ui_gesture();
}

void guides_pull(Guide g, GuidePart part)
{
    assist.guides = true;           /* to pull one out is to want to see them */
    if (guide_tidy(&g)) hold(g, part, -1);
    ui_dirty_all();
}

/* ---- finding them ---- */

static float away(double x, double y) { return hypotf(view_x(x) - in.x, view_y(y) - in.y); }

static void part_point(const Guide *g, double aspect, GuidePart part, double *x, double *y)
{
    *x = g->x;
    *y = g->y;
    if (part == PART_TURN) guide_point(g, aspect, view_reach(ARM), x, y);
    if (part == PART_FROM || part == PART_TO) guide_point(g, aspect, g->angle + (part == PART_TO ? g->sweep : 0), x, y);
}

static bool has_part(const Guide *g, GuidePart part)
{
    if (g->shape == GUIDE_STRAIGHT || part == PART_BODY) return false;
    if (part == PART_MIDDLE) return true;
    return part == PART_TURN ? g->shape == GUIDE_ANGLED : g->shape == GUIDE_ARC && g->sweep < 360;
}

static void find(const Canvas *c, double aspect)
{
    float best = dp(4);
    double x, y;
    for (int i = 0; i < c->guide.n; i++) {
        const Guide *g = &c->guide.v[i];
        guide_closest(g, aspect, view_back_x(in.x), view_back_y(in.y), &x, &y);
        float d = g->shape == GUIDE_STRAIGHT ? fabsf(g->vertical ? view_x(g->at) - in.x : view_y(g->at) - in.y) : away(x, y);
        if (d <= best) { best = d; over = i; over_part = PART_BODY; }
    }
    /* what is held by a point goes first */
    best = dp(7);
    for (int i = 0; i < c->guide.n; i++)
        for (int k = PART_MIDDLE; k <= PART_TO; k++) {
            if (!has_part(&c->guide.v[i], (GuidePart)k)) continue;
            part_point(&c->guide.v[i], aspect, (GuidePart)k, &x, &y);
            float d = away(x, y);
            if (d <= best) { best = d; over = i; over_part = (GuidePart)k; }
        }
}

static Cursor cursor_of(const Guide *g, GuidePart part)
{
    if (g->shape == GUIDE_STRAIGHT) return g->vertical ? CURSOR_WE : CURSOR_NS;
    if (part == PART_MIDDLE || g->shape == GUIDE_ANGLED) return part == PART_TURN ? CURSOR_HAND : CURSOR_MOVE;
    if (part != PART_BODY) return CURSOR_HAND;
    return fabsf(in.x - view_x(g->x)) > fabsf(in.y - view_y(g->y)) ? CURSOR_WE : CURSOR_NS;
}

bool guides_mouse(const Project *p, const Canvas *c, Rect top, Rect left, Rect corner, bool free, bool can_take)
{
    static float lx, ly;
    if (drag.on) {
        ui_set_cursor(cursor_of(&drag.now, drag.part));
        if (in.x != lx || in.y != ly) follow(p, c);
        lx = in.x;
        ly = in.y;
        if (!in.down[MOUSE_LEFT]) end();
        return true;
    }
    over = -1;
    if (!free) return false;
    const Rect from[3] = { top, left, corner };
    const Cursor cursor[3] = { CURSOR_NS, CURSOR_WE, CURSOR_MOVE };
    for (int k = 0; k < 3; k++) {               /* from the top one come horizontal guides, from the corner one at 45 degrees */
        if (rect_empty(from[k])) continue;
        Act a = ui_act(ui_id("ruler", k), from[k]);
        if (a.hot) ui_set_cursor(cursor[k]);
        if (!a.pressed) { if (a.hot) return true; continue; }
        guides_pull(k < 2 ? (Guide){ .vertical = k == 1 } : (Guide){ .shape = GUIDE_ANGLED, .angle = 45 }, PART_MIDDLE);
        return true;
    }
    if (!can_take || !assist.guides || assist.locked || !ui_over(view_now.box)) return false;
    find(c, p->aspect);
    if (over < 0) {
        if (in.pressed[MOUSE_LEFT] && ties.n) { ties.n = 0; ui_dirty_all(); }
        return false;
    }
    ui_set_cursor(cursor_of(&c->guide.v[over], over_part));
    if (ui_act(ui_id("guide", 0), view_now.box).pressed) {
        hold(c->guide.v[over], over_part, over);
        lx = in.x;
        ly = in.y;
    }
    return true;
}

/* ---- drawing ---- */

static void straight(bool vertical, double at, u32 color)
{
    Rect b = view_now.box;
    float v = floorf(vertical ? view_x(at) : view_y(at));
    draw_rect(vertical ? (Rect){ v, b.y0, v + 1, b.y1 } : (Rect){ b.x0, v, b.x1, v + 1 }, 0, color);
}

static void segment(double x0, double y0, double x1, double y1, u32 color)
{
    Rect b = view_now.box;
    float ax = view_x(x0), ay = view_y(y0), bx = view_x(x1), by = view_y(y1);
    if (fmax2(ax, bx) < b.x0 || fmin2(ax, bx) > b.x1 || fmax2(ay, by) < b.y0 || fmin2(ay, by) > b.y1) return;
    draw_line(ax, ay, bx, by, 1.2f, color);
}

static void shape(const Guide *g, double aspect, u32 color)
{
    double x0, y0, x1, y1;
    if (g->shape == GUIDE_STRAIGHT) { straight(g->vertical, g->at, color); return; }
    if (g->shape == GUIDE_ANGLED) {
        /* from the place nearest to the middle of the view, as far as the view goes */
        Rect b = view_now.box;
        Guide near_ = *g;
        double far_ = (rect_w(b) + rect_h(b)) / view_now.zoom * fmax(1, aspect / view_now.ax);
        guide_closest(g, aspect, view_back_x((b.x0 + b.x1) / 2), view_back_y((b.y0 + b.y1) / 2), &near_.x, &near_.y);
        guide_point(&near_, aspect, -far_, &x0, &y0);
        guide_point(&near_, aspect, far_, &x1, &y1);
        segment(x0, y0, x1, y1, color);
        return;
    }
    /* as many sides as needed to be a tenth of a pixel from the true curve */
    double r = fmax(1, g->radius * view_now.zoom * fmax(1, view_now.ax / aspect)), step = 2 * acos(1 - fmin(.5, .1 / r)) * 180 / 3.14159265358979;
    int n = (int)fmin(20000, ceil(g->sweep / step));
    guide_point(g, aspect, g->angle, &x0, &y0);
    for (int i = 1; i <= n; i++) {
        guide_point(g, aspect, g->angle + g->sweep * i / n, &x1, &y1);
        segment(x0, y0, x1, y1, color);
        x0 = x1;
        y0 = y1;
    }
}

static void handles_of(const Guide *g, double aspect, u32 color, bool all)
{
    double x, y;
    for (int k = PART_MIDDLE; k <= PART_TO; k++) {
        if (!has_part(g, (GuidePart)k) || (k == PART_TURN && !all)) continue;
        part_point(g, aspect, (GuidePart)k, &x, &y);
        float r = dp(k == PART_MIDDLE ? 3 : 4), sx = view_x(x), sy = view_y(y);
        draw_rect((Rect){ sx - r - 1, sy - r - 1, sx + r + 1, sy + r + 1 }, r + 1, 0xA0000000);
        draw_rect((Rect){ sx - r, sy - r, sx + r, sy + r }, r, color);
    }
}

static const char *label(const Project *p)
{
    static char s[120];
    const Guide *g = &drag.now;
    if (g->shape == GUIDE_STRAIGHT) return guides_text(p, g->at);
    if (drag.part == PART_TURN || drag.part == PART_FROM) snprintf(s, sizeof s, "%.1f\xC2\xB0", g->angle);
    else if (drag.part == PART_TO) snprintf(s, sizeof s, "%.1f\xC2\xB0", g->sweep);
    else if (g->shape == GUIDE_ARC && drag.part == PART_BODY) snprintf(s, sizeof s, "R %s", guides_text(p, g->radius));
    else {
        snprintf(s, sizeof s, "%s, ", guides_text(p, g->x));
        size_t n = strlen(s);
        snprintf(s + n, sizeof s - n, "%s", guides_text(p, g->y));
    }
    return s;
}

void guides_draw(const Project *p, const Canvas *c, bool handles)
{
    int held = drag.on && drag.made ? drag.which : over;
    if (assist.guides)
        for (int i = 0; i < c->guide.n; i++) {
            const Guide *g = &c->guide.v[i];
            bool on = i == held || ties_picked(END_GUIDE, g->id);
            shape(g, p->aspect, on ? theme.accent : COLOR);
            if (handles && !assist.locked) handles_of(g, p->aspect, on ? theme.accent : COLOR, i == held);
        }
    SnapHold h = snap_hold();
    for (int k = 0; k < 2; k++) {
        if (h.on[k]) straight(k == 0, h.at[k], theme.accent);
        if (h.free_[k] && h.free_[k] <= c->guide.n) shape(&c->guide.v[h.free_[k] - 1], p->aspect, theme.accent);
    }
    if (!drag.on) return;
    if (!drag.made && (drag.moved || drag.now.shape != GUIDE_STRAIGHT) && !thrown()) {
        shape(&drag.now, p->aspect, theme.accent);
        handles_of(&drag.now, p->aspect, theme.accent, false);
    }
    if (thrown()) return;
    const char *s = label(p);
    Rect t = rect(in.x + dp(14), in.y + dp(14), text_dp(FONT_REGULAR, TEXT_SMALL, s) + dp(12), dp(20));
    draw_rect(t, dp(3), theme.popup);
    draw_text(t, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.text, s);
}
