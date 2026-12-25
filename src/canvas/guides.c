#include "canvas/guides.h"
#include "app/commands.h"
#include "canvas/aims.h"
#include "canvas/assist.h"
#include "canvas/snap.h"
#include "canvas/ties.h"
#include "doc/edit.h"

#define ARM 64.f                /* from the point of a line to what turns it, in dp */

/* made: it is in the document already, and it is number `which`. `from` and `now` hold their curves. */
static struct { bool on, made, moved, more; int which, point; u32 gesture; GuidePart part; Guide from, now; double x, y; float sx, sy; } drag;
static int over = -1, over_point;
static GuidePart over_part;
static u32 point_of;            /* the guide whose point is chosen, and which one it is */
static int point_at;

const char *guides_text(const Project *p, double at)
{
    static char s[48];
    snprintf(s, sizeof s, "%.*f %s", unit_decimals(p->unit), at / unit_px(p->unit, p->dpi), unit_names[p->unit]);
    return s;
}

const char *guides_kind(const Guide *g)
{
    return g->shape == GUIDE_LINE ? "guide.line" : g->shape == GUIDE_CURVE ? "guide.curve" : g->sweep >= 360 ? "guide.circle" : "guide.arc";
}

int guides_chosen(const Canvas *c)
{
    for (int i = ties.n - 1; c && i >= 0; i--) if (ties.pick[i].kind == END_GUIDE) return canvas_find_guide(c, ties.pick[i].id);
    return -1;
}

int guides_point(u32 guide) { return point_of == guide ? point_at : -1; }

u32 guides_add(Guide g)
{
    g.id = doc_new_id();
    assist.guides = true;           /* to make one is to want to see them */
    edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = -1, .guide = g });
    ties_pick((End){ .kind = END_GUIDE, .id = g.id }, false);
    ui_dirty_all();
    return g.id;
}

/* Out of the picture area a guide is not wanted, unless it is its size that goes there. */
static bool thrown(void)
{
    bool place = drag.part == PART_MIDDLE || (drag.part == PART_BODY && drag.now.shape != GUIDE_ARC);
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

static void now_is(Guide *g)            /* takes it */
{
    guide_leave(&drag.now);
    drag.now = *g;
}

static void follow(const Project *p, const Canvas *c)
{
    Guide g = drag.from;
    float mx = view_back_x(in.x, in.y), my = view_back_y(in.x, in.y);
    double x = mx, y = my, at, line, aspect = p->aspect;
    char axis = guide_axis(&g, &at);
    if (hypotf(in.x - drag.sx, in.y - drag.sy) >= dp(3)) drag.moved = true;
    if (!drag.moved) return;
    guide_hold(&g);
    snap_ignore(drag.made ? drag.which : -1);
    if (axis && drag.part == PART_BODY) {
        double v = floor((axis == 'x' ? x : y) + .5);
        if (!in.alt) snap_value(c, axis == 'x', view_reach(assist.range), drag.made ? drag.which : -1, &v, &line);
        *(axis == 'x' ? &g.x : &g.y) = v;
    } else if (drag.part == PART_TURN || drag.part == PART_FROM || drag.part == PART_TO) {
        double a = tidy_angle(guide_angle_to(g.x, g.y, aspect, x, y));
        if (drag.part == PART_TURN) g.angle = a;
        else if (drag.part == PART_TO) g.sweep = between(g.angle, a);
        else { g.sweep = between(a, g.angle + g.sweep); g.angle = a; }
    } else if (drag.part == PART_BODY && g.shape == GUIDE_LINE && g.length) {
        /* any of its three places is pulled */
        double pt[3][2], dx = floor(x - drag.x + .5), dy = floor(y - drag.y + .5);
        for (int i = 0; i < 3; i++) guide_key(&g, aspect, KEY_START + i, &pt[i][0], &pt[i][1]);
        if (in.shift) { if (fabs(dx) > fabs(dy)) dy = 0; else dx = 0; }
        if (!in.alt) snap_points(c, view_reach(assist.range), (const double (*)[2])pt, 3, &dx, &dy);
        g.x += dx;
        g.y += dy;
    } else {
        if (!in.alt) snap_point(c, view_reach(assist.range), &mx, &my);
        bool held = mx != view_back_x(in.x, in.y) || my != view_back_y(in.x, in.y);
        x = held ? mx : floor(x + .5);
        y = held ? my : floor(y + .5);
        if (drag.part == PART_KEY && in.shift) {
            double ox, oy;
            guide_key(&g, aspect, drag.point == KEY_START ? KEY_END : KEY_START, &ox, &oy);
            Guide way = guide_line(ox, oy, floor(guide_angle_to(ox, oy, aspect, x, y) / 15 + .5) * 15);
            guide_closest(&way, aspect, x, y, &x, &y);
            snap_release();
        }
        if (drag.part == PART_KEY) guide_drag_key(&g, aspect, drag.point, x, y);
        else if (drag.part == PART_POINT) guide_drag_point(&g, drag.point, x, y, in.alt);
        else if (drag.part == PART_MIDDLE) { g.x = x; g.y = y; }
        else if (g.shape == GUIDE_ARC) {
            double r = hypot((x - g.x) * aspect, y - g.y);
            g.radius = fmax(1, held ? r : floor(r + .5));
        } else guide_move(&g, (const double[6]){ 1, 0, x - drag.x, 0, 1, y - drag.y }, aspect);
    }
    snap_ignore(-1);
    if (!guide_tidy(&g)) { guide_leave(&g); return; }
    now_is(&g);
    if (!drag.made || thrown()) return;
    guide_hold(&g);
    edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = drag.which, .b = drag.part == PART_KEY ? drag.point : 0, .guide = g, .gesture = drag.gesture });
}

static void end(void)
{
    bool out = thrown();
    if (!drag.made && !out && drag.moved) { guide_hold(&drag.now); guides_add(drag.now); }
    if (drag.made && out) edit_do((Edit){ .kind = EDIT_GUIDE_DELETE, .a = drag.which, .gesture = drag.gesture });
    if (drag.made && !drag.moved && (drag.part == PART_BODY || drag.part == PART_MIDDLE)) ties_pick((End){ .kind = END_GUIDE, .id = drag.from.id }, drag.more);
    guide_leave(&drag.from);
    guide_leave(&drag.now);
    drag.on = false;
    snap_release();
}

static void hold(Guide g, GuidePart part, int which, int point)
{
    memset(&drag, 0, sizeof drag);
    drag.on = true;
    drag.made = which >= 0;
    drag.which = which;
    drag.point = point;
    drag.more = in.shift || in.ctrl;
    drag.part = part;
    drag.from = drag.now = g;
    guide_hold(&g);
    guide_hold(&g);
    drag.x = view_back_x(in.x, in.y);
    drag.y = view_back_y(in.x, in.y);
    drag.sx = in.x;
    drag.sy = in.y;
    drag.gesture = ui_gesture();
}

/* ---- finding them ---- */

static float away(double x, double y) { return hypotf(view_x(x, y) - in.x, view_y(x, y) - in.y); }

/* A line turns around its point when it is seen, and if not around the middle of what is seen of it. */
static Guide centred(const Guide *g, double aspect)
{
    Guide n = *g;
    const Rect b = view_now.box;
    if (g->shape == GUIDE_LINE && !g->length && !rect_has(rect_inset(b, dp(ARM)), view_x(g->x, g->y), view_y(g->x, g->y))) guide_closest(g, aspect, view_back_x((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2), view_back_y((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2), &n.x, &n.y);
    return n;
}

typedef struct { GuidePart part; int point; double x, y; } Handle;

/* What it can be held by; all: also what is only shown when it is chosen. False after the last one. */
static bool handle(const Guide *g, double aspect, int i, Handle *h)
{
    *h = (Handle){ PART_POINT, i, 0, 0 };
    if (g->shape == GUIDE_CURVE) {
        if (i >= g->curve->n) return false;
        h->x = g->curve->pt[i][0];
        h->y = g->curve->pt[i][1];
        return true;
    }
    if (g->shape == GUIDE_LINE && g->length) {
        *h = (Handle){ PART_KEY, i ? KEY_END : KEY_START, 0, 0 };
        return i < 2 && guide_key(g, aspect, h->point, &h->x, &h->y);
    }
    if (g->shape == GUIDE_LINE) {
        Guide n = centred(g, aspect);
        h->part = PART_TURN;
        guide_point(&n, aspect, view_reach(ARM), &h->x, &h->y);
        return !i;
    }
    static const GuidePart parts[3] = { PART_MIDDLE, PART_FROM, PART_TO };
    if (i >= (g->sweep < 360 ? 3 : 1)) return false;
    h->part = parts[i];
    h->x = g->x;
    h->y = g->y;
    if (i) guide_point(g, aspect, g->angle + (i == 2 ? g->sweep : 0), &h->x, &h->y);
    return true;
}

static bool shown(const Guide *g, GuidePart part, bool hovered)
{
    if (guide_still(g)) return false;
    return part == PART_MIDDLE || ties_picked(END_GUIDE, g->id) || (hovered && part != PART_POINT);
}

static void find(const Canvas *c, double aspect, GuideTake take)
{
    int last = over;
    float best = dp(4);
    double x, y;
    over = -1;
    for (int i = 0; i < c->guide.n; i++) {
        const Guide *g = &c->guide.v[i];
        if (guide_unseen(g) || (take != TAKE_ALL && !ties_picked(END_GUIDE, g->id))) continue;
        if (take != TAKE_ALL && g->shape != GUIDE_CURVE) continue;             /* the others are not in the way of drawing from them */
        guide_closest(g, aspect, view_back_x(in.x, in.y), view_back_y(in.x, in.y), &x, &y);
        float d = away(x, y);
        if (d <= best) { best = d; over = i; over_part = PART_BODY; }
    }
    /* what is held by a point goes first */
    best = dp(7);
    for (int i = 0; i < c->guide.n; i++) {
        const Guide *g = &c->guide.v[i];
        Handle h;
        if (guide_unseen(g) || (take != TAKE_ALL && !ties_picked(END_GUIDE, g->id))) continue;
        for (int k = 0; handle(g, aspect, k, &h); k++) {
            if (!shown(g, h.part, i == last)) { if (h.part == PART_POINT) break; continue; }
            float d = away(h.x, h.y);
            if (d < best) { best = d; over = i; over_part = h.part; over_point = h.point; }
        }
    }
}

static Cursor cursor_of(const Guide *g, GuidePart part)
{
    double at;
    char axis = guide_axis(g, &at);
    if (part == PART_KEY) return CURSOR_CROSS;
    if (part == PART_TURN || part == PART_FROM || part == PART_TO) return CURSOR_HAND;
    if (part != PART_BODY || g->shape == GUIDE_CURVE || (g->shape == GUIDE_LINE && !axis)) return CURSOR_MOVE;
    if (axis) return axis == 'x' ? view_cursor(1, 0) : view_cursor(0, 1);
    return fabsf(in.x - view_x(g->x, g->y)) > fabsf(in.y - view_y(g->x, g->y)) ? CURSOR_WE : CURSOR_NS;
}

/* A double click: one more point where it is, or one less. */
static void points(const Guide *old, double aspect)
{
    Guide g = *old;
    guide_hold(&g);
    int at = over_part == PART_POINT ? -1 : guide_add_point(&g, aspect, view_back_x(in.x, in.y), view_back_y(in.x, in.y));
    bool done = over_part == PART_POINT ? guide_drop_point(&g, over_point) : at >= 0;
    point_of = g.id;
    point_at = at;
    if (done) edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = over, .guide = g }); else guide_leave(&g);
}

bool guides_mouse(const Project *p, const Canvas *c, Rect top, Rect left, Rect corner, bool free, GuideTake take)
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
    if (over >= c->guide.n) over = -1;
    if (!free) { over = -1; return false; }
    const Rect from[3] = { top, left, corner };
    const Cursor cursor[3] = { CURSOR_NS, CURSOR_WE, CURSOR_MOVE };
    for (int k = 0; k < 3; k++) {               /* from the top one they come across, from the left one upright, from the corner at 45 degrees */
        if (rect_empty(from[k])) continue;
        Act a = ui_act(ui_id("ruler", k), from[k]);
        if (a.hot) ui_set_cursor(cursor[k]);
        if (!a.pressed) { if (a.hot) { over = -1; return true; } continue; }
        assist.guides = true;
        hold(guide_line(c->w / 2., c->h / 2., k == 2 ? 45 : k * 90), PART_BODY, -1, 0);
        if (k == 2) { drag.x = c->w / 2.; drag.y = c->h / 2.; }
        ui_dirty_all();
        return true;
    }
    if (take == TAKE_NONE || !assist.guides || assist.locked || !ui_over(view_now.box)) { over = -1; return false; }
    find(c, p->aspect, take);
    if (over < 0) {
        if (in.pressed[MOUSE_LEFT] && take == TAKE_ALL && ties.n) { ties.n = 0; ui_dirty_all(); }
        return false;
    }
    const Guide *g = &c->guide.v[over];
    bool still = guide_still(g);
    ui_set_cursor(still ? CURSOR_HAND : cursor_of(g, over_part));
    Act a = ui_act(ui_id("guide", 0), view_now.box);
    if (a.pressed || a.menu) point_of = 0;
    if (a.menu) {
        if (!ties_picked(END_GUIDE, g->id)) ties_pick((End){ .kind = END_GUIDE, .id = g->id }, false);
        command_menu("guide", (Rect){ in.x, in.y, in.x, in.y });
    } else if (a.pressed && still) ties_pick((End){ .kind = END_GUIDE, .id = g->id }, in.shift || in.ctrl);
    else if (a.pressed && a.twice && g->shape == GUIDE_CURVE) points(g, p->aspect);
    else if (a.pressed) {
        if (over_part == PART_POINT) { point_of = g->id; point_at = over_point; ui_dirty_all(); }
        hold(over_part == PART_TURN ? centred(g, p->aspect) : *g, over_part, over, over_point);
        lx = in.x;
        ly = in.y;
    }
    return true;
}

/* ---- drawing ---- */

static void segment(double x0, double y0, double x1, double y1, u32 color)
{
    Rect b = view_now.box;
    float ax = view_x(x0, y0), ay = view_y(x0, y0), bx = view_x(x1, y1), by = view_y(x1, y1);
    if (fmax2(ax, bx) < b.x0 || fmin2(ax, bx) > b.x1 || fmax2(ay, by) < b.y0 || fmin2(ay, by) > b.y1) return;
    draw_line(ax, ay, bx, by, 1.2f, color);
}

/* From the place nearest to the middle of the view, as far as the view goes. */
static void endless(const Guide *g, double aspect, u32 color)
{
    double x0, y0, x1, y1;
    Rect b = view_now.box;
    Guide near_ = *g;
    double far_ = (rect_w(b) + rect_h(b)) / view_now.zoom * fmax(1, aspect / view_now.ax);
    guide_closest(g, aspect, view_back_x((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2), view_back_y((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2), &near_.x, &near_.y);
    guide_point(&near_, aspect, -far_, &x0, &y0);
    guide_point(&near_, aspect, far_, &x1, &y1);
    segment(x0, y0, x1, y1, color);
}

static void straight(bool vertical, double at, u32 color)
{
    if (view_now.angle) { endless(&(Guide){ .shape = GUIDE_LINE, .x = at, .y = at, .angle = vertical ? 90 : 0 }, 1, color); return; }
    Rect b = view_now.box;
    float v = floorf(vertical ? view_x(at, 0) : view_y(0, at));
    draw_rect(vertical ? (Rect){ v, b.y0, v + 1, b.y1 } : (Rect){ b.x0, v, b.x1, v + 1 }, 0, color);
}

void guides_thread(double x0, double y0, double x1, double y1, u32 color) { segment(x0, y0, x1, y1, color_alpha(color, .5f)); }

/* In as many straight pieces as needed to be a tenth of a pixel from the true one. */
static void piece(Cubic c, u32 color)
{
    float x[4], y[4], bend = 0;
    double from[2], to[2];
    for (int i = 0; i < 4; i++) { x[i] = view_x(c[i][0], c[i][1]); y[i] = view_y(c[i][0], c[i][1]); }
    const Rect b = view_now.box;
    if (fmax2(fmax2(x[0], x[1]), fmax2(x[2], x[3])) < b.x0 || fmin2(fmin2(x[0], x[1]), fmin2(x[2], x[3])) > b.x1 || fmax2(fmax2(y[0], y[1]), fmax2(y[2], y[3])) < b.y0 || fmin2(fmin2(y[0], y[1]), fmin2(y[2], y[3])) > b.y1) return;
    for (int i = 0; i < 2; i++) bend = fmax2(bend, hypotf(x[i] - 2 * x[i + 1] + x[i + 2], y[i] - 2 * y[i + 1] + y[i + 2]));
    int n = iclamp((int)ceilf(sqrtf(bend * 6 / .8f)), 1, 400);
    memcpy(from, c[0], sizeof from);
    for (int i = 1; i <= n; i++) {
        cubic_at(c, (double)i / n, to);
        segment(from[0], from[1], to[0], to[1], color);
        memcpy(from, to, sizeof from);
    }
}

void guides_shape(const Guide *g, double aspect, u32 color)
{
    double x0, y0, x1, y1, at;
    char axis = guide_axis(g, &at);
    if (axis) { straight(axis == 'x', at, color); return; }
    if (g->shape == GUIDE_CURVE) { for (int i = 0; i < g->curve->pieces; i++) piece(g->curve->cubic[i], color); return; }
    if (g->shape == GUIDE_LINE && g->length) {
        guide_key(g, aspect, KEY_END, &x1, &y1);
        segment(g->x, g->y, x1, y1, color);
        return;
    }
    if (g->shape == GUIDE_LINE) { endless(g, aspect, color); return; }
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

void guides_dot(double x, double y, float size, u32 color)
{
    float r = dp(size), sx = view_x(x, y), sy = view_y(x, y);
    if (!rect_has(rect_inset(view_now.box, -r), sx, sy)) return;
    draw_rect((Rect){ sx - r - 1, sy - r - 1, sx + r + 1, sy + r + 1 }, r + 1, 0xA0000000);
    draw_rect((Rect){ sx - r, sy - r, sx + r, sy + r }, r, color);
}

/* What pulls from the curve, and to what. */
static void arms(const Curve *v, u32 color)
{
    if (v->kind == CURVE_THROUGH) return;
    for (int i = 0; i + 1 < v->n + v->closed; i++) {
        int k = (i + 1) % v->n;
        if (v->kind == CURVE_SMOOTH || i % 3 != 1) guides_thread(v->pt[i][0], v->pt[i][1], v->pt[k][0], v->pt[k][1], color);
    }
}

static void handles_of(const Guide *g, double aspect, u32 color, bool hovered)
{
    Handle h;
    if (g->shape == GUIDE_CURVE && ties_picked(END_GUIDE, g->id)) arms(g->curve, color);
    for (int i = 0; handle(g, aspect, i, &h); i++) {
        if (!shown(g, h.part, hovered)) { if (h.part == PART_POINT) break; continue; }
        bool on = h.part == PART_POINT && guides_point(g->id) == h.point, pulls = h.part == PART_POINT && g->curve->kind == CURVE_BEZIER && i % 3;
        guides_dot(h.x, h.y, h.part == PART_MIDDLE || pulls ? 3 : on ? 5 : 4, on ? theme.text : color);
    }
}

static const char *label(const Project *p)
{
    static char s[120];
    const Guide *g = &drag.now;
    double at, x = g->x, y = g->y;
    if (drag.part == PART_TURN || drag.part == PART_FROM) snprintf(s, sizeof s, "%.1f\xC2\xB0", g->angle);
    else if (drag.part == PART_TO) snprintf(s, sizeof s, "%.1f\xC2\xB0", g->sweep);
    else if (drag.part == PART_KEY) snprintf(s, sizeof s, "%s   %.1f\xC2\xB0", guides_text(p, g->length), g->angle);
    else if (guide_axis(g, &at)) return guides_text(p, at);
    else if (g->shape == GUIDE_ARC && drag.part == PART_BODY) snprintf(s, sizeof s, "R %s", guides_text(p, g->radius));
    else {
        if (drag.part == PART_POINT) { x = g->curve->pt[drag.point][0]; y = g->curve->pt[drag.point][1]; }
        snprintf(s, sizeof s, "%s, ", guides_text(p, x));
        size_t n = strlen(s);
        snprintf(s + n, sizeof s - n, "%s", guides_text(p, y));
    }
    return s;
}

void guides_label(const char *s)
{
    Rect t = rect(in.x + dp(14), in.y + dp(14), text_dp(FONT_REGULAR, TEXT_SMALL, s) + dp(12), dp(20));
    draw_rect(t, dp(3), theme.popup);
    draw_text(t, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.text, s);
}

void guides_draw(const Project *p, const Canvas *c, bool handles)
{
    aims_draw(c, p->aspect);
    handles &= drag.on || ui_over(view_now.box);         /* with the mouse in another panel they are only in the way */
    int held = drag.on && drag.made ? drag.which : over;
    if (assist.guides)
        for (int i = 0; i < c->guide.n; i++) {
            const Guide *g = &c->guide.v[i];
            if (guide_unseen(g)) continue;
            u32 color = i == held || ties_picked(END_GUIDE, g->id) ? theme.accent : guides_color(g);
            guides_shape(g, p->aspect, color);
            if (handles && !assist.locked) handles_of(g, p->aspect, color, i == held);
        }
    SnapHold h = snap_hold();
    for (int k = 0; k < 2; k++) {
        if (h.on[k]) straight(k == 0, h.at[k], theme.accent);
        if (h.free_[k] > 0 && h.free_[k] <= c->guide.n) guides_shape(&c->guide.v[h.free_[k] - 1], p->aspect, theme.accent);
        if (h.free_[k] < 0) guides_shape(&h.line[k], p->aspect, theme.accent);
    }
    if (h.point) guides_dot(h.x, h.y, 5, theme.accent);
    if (!drag.on || thrown()) return;
    if (!drag.made && drag.moved) guides_shape(&drag.now, p->aspect, theme.accent);
    if (drag.moved || !drag.made) guides_label(label(p));
}
