#include "canvas/handles.h"
#include "canvas/assist.h"
#include "canvas/draft.h"
#include "canvas/snap.h"
#include "dock/dock.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "doc/transform.h"
#include "platform/win.h"
#include "tools/tool.h"
#include "ui/widgets.h"

#define GRIP 9.f                /* of a handle, in dp */
#define ARM 24.f                /* how far away the one that turns is */
enum { TURN = 8, NONE };        /* 0 to 7: the others, from the upper left corner and clockwise */

static const int side[8][2] = { { -1, -1 }, { 0, -1 }, { 1, -1 }, { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 } };

/* how big it is, that the paint thread looks for; and of what that was */
static struct { u32 layer; int box[4]; bool known; } found;
static struct { u32 layer, changes; const void *store, *selected; } asked;

static struct { bool on; int which; u32 layer, gesture; int box[4]; double gx, gy, from, m[9]; bool bent, sent; } drag;      /* bent: m is all of it, as in Affine */
static bool shown;
static u32 chosen, last, where;         /* the one to be seen with any tool; the one that was active, and in which canvas */
static const char *with = "";           /* and that tool */
static int hot = NONE;

static void bounds(u32 layer, const int box[4])
{
    found.layer = layer;
    memcpy(found.box, box, sizeof found.box);
    found.known = box[2] > box[0] && box[3] > box[1];
    dock_dirty("canvas");
}

static void look(const Canvas *c, const Layer *l)
{
    if (asked.layer == l->id && asked.store == l->store && asked.selected == c->selected && asked.changes == paint_changes()) return;
    found.known &= asked.layer == l->id && asked.store == l->store && asked.selected == c->selected;
    asked.layer = l->id;
    asked.store = l->store;
    asked.selected = c->selected;
    asked.changes = paint_changes();
    paint_bounds(bounds);
}

static bool fixed(const Layer *l) { return layer_still(l) || l->follow || (l->live.of && l->live.axis); }

/* ---- what it does ---- */

static double least(double s, double size)
{
    double lo = 1 / size, hi = fmax(1, CANVAS_MOST * 2. / size);
    return fabs(s) < lo ? (s < 0 ? -lo : lo) : fmin(hi, fmax(-hi, s));
}

Stretch handles_stretch(const int b[4], int hx, int hy, double x, double y, bool even, bool middle)
{
    double w = b[2] - b[0], h = b[3] - b[1], cx = (b[0] + b[2]) / 2., cy = (b[1] + b[3]) / 2., from = middle ? 0 : 1;
    double ax = cx - from * hx * w / 2, ay = cy - from * hy * h / 2;                        /* what stays */
    double dx = hx * w / (middle ? 2 : 1), dy = hy * h / (middle ? 2 : 1), sx = 1, sy = 1;  /* from there to the handle */
    if (even) {                         /* of a side, only that one can turn over */
        sx = sy = least(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), fmin(w, h));
        if (!hx) sx = fabs(sx);
        if (!hy) sy = fabs(sy);
    } else {
        if (hx) sx = least((x - ax) / dx, w);
        if (hy) sy = least((y - ay) / dy, h);
    }
    return (Stretch){ sx, sy, (ax - cx) * (1 - sx), (ay - cy) * (1 - sy) };
}

void handles_bend(const int b[4], int hx, int hy, double dx, double dy, bool middle, bool straight, double to[4][2])
{
    for (int i = 0; i < 4; i++) { to[i][0] = b[i & 1 ? 2 : 0]; to[i][1] = b[i >> 1 ? 3 : 1]; }
    if (!hx || !hy) {                   /* a side, both of its corners alike */
        if (straight) { if (hx) dx = 0; else dy = 0; }
        for (int i = 0; i < 4; i++) {
            int on = hx ? (i & 1 ? hx : -hx) : i >> 1 ? hy : -hy;
            double k = on > 0 ? 1 : middle ? -1 : 0;
            to[i][0] += dx * k;
            to[i][1] += dy * k;
        }
        return;
    }
    int i = (hx > 0) + 2 * (hy > 0);
    bool along = fabs(dx) > fabs(dy);
    if (straight) { if (along) dy = 0; else dx = 0; }
    to[i][0] += dx;
    to[i][1] += dy;
    if (middle && straight) to[i ^ (along ? 1 : 2)][!along] -= along ? dx : dy;
    else if (middle) { to[i ^ 3][0] -= dx; to[i ^ 3][1] -= dy; }
}

static void send(const double m[static 9], bool bent)
{
    static const double same[9] = { 0, 1, 1 };
    if ((!memcmp(drag.m, m, sizeof drag.m) && bent == drag.bent) || (!drag.sent && !bent && !memcmp(m, same, sizeof same))) return;
    memcpy(drag.m, m, sizeof drag.m);
    drag.sent = true;
    drag.bent = bent;
    Edit e = { .kind = EDIT_LAYER_SCALE, .layer = drag.layer, .b = 1, .c = bent, .gesture = drag.gesture };
    memcpy(e.m, m, sizeof drag.m);
    edit_do(e);
}

static void pull(const Canvas *c)
{
    const int *b = drag.box;
    double x = view_back_x(in.x, in.y) + drag.gx, y = view_back_y(in.x, in.y) + drag.gy, line, m[9] = { 0, 1, 1 };
    if (drag.which == TURN) {
        double a = (atan2(view_back_y(in.x, in.y) - (b[1] + b[3]) / 2., view_back_x(in.x, in.y) - (b[0] + b[2]) / 2.) - drag.from) * 180 / IRO_PI;
        double near_ = floor(a / 45 + .5) * 45;
        if (in.shift) a = floor(a / 15 + .5) * 15;
        else if (assist.snap && fabs(a - near_) < 1.5) a = near_;
        a -= 360 * floor((a + 180) / 360);
        m[0] = floor(a * 10 + .5) / 10;
        send(m, false);
        return;
    }
    int hx = side[drag.which][0], hy = side[drag.which][1];
    double reach = view_reach(assist.range);
    bool even = !in.shift;
    if (in.ctrl) {
        double fx = b[0] + (b[2] - b[0]) * (hx + 1) / 2., fy = b[1] + (b[3] - b[1]) * (hy + 1) / 2., to[4][2];
        Affine a;
        if (hx) snap_value(c, true, reach, -1, &x, &line);
        if (hy) snap_value(c, false, reach, -1, &y, &line);
        handles_bend(b, hx, hy, x - fx, y - fy, in.alt, in.shift, to);
        if (affine_corners(b, to, &a)) send(a.m, true);         /* with a dent it stays as it was */
        return;
    }
    Stretch s = handles_stretch(b, hx, hy, x, y, even, in.alt);
    if (hx && hy && even) {             /* the corner goes along its diagonal, and the magnet acts on where it is on it */
        double cx = (b[0] + b[2]) / 2., cy = (b[1] + b[3]) / 2., w = b[2] - b[0], h = b[3] - b[1];
        double px = cx + s.dx + hx * s.sx * w / 2, py = cy + s.dy + hy * s.sy * h / 2, vx = px, vy = py;
        double ax = in.alt ? cx : cx - hx * w / 2, ay = in.alt ? cy : cy - hy * h / 2;
        if (snap_value(c, true, reach, -1, &vx, &line)) { y = ay + (vx - ax) * hy * h / (hx * w); x = vx; }
        else if (snap_value(c, false, reach, -1, &vy, &line)) { x = ax + (vy - ay) * hx * w / (hy * h); y = vy; }
    } else {
        if (hx) snap_value(c, true, reach, -1, &x, &line);
        if (hy) snap_value(c, false, reach, -1, &y, &line);
    }
    s = handles_stretch(b, hx, hy, x, y, even, in.alt);
    m[1] = s.sx; m[2] = s.sy; m[3] = s.dx; m[4] = s.dy;
    send(m, false);
}

/* ---- where they are ---- */

static void place(int i, const int b[4], float *x, float *y)
{
    double px = (b[0] + b[2]) / 2., py = b[1];
    if (i == TURN) {                    /* over it; under it when there it would not be seen */
        float ux = view_now.s * dp(ARM), uy = -view_now.c * dp(ARM);
        *x = view_x(px, py) + ux;
        *y = view_y(px, py) + uy;
        if (rect_has(rect_inset(view_now.box, dp(GRIP)), *x, *y)) return;
        *x = view_x(px, b[3]) - ux;
        *y = view_y(px, b[3]) - uy;
        return;
    }
    px = b[0] + (b[2] - b[0]) * (side[i][0] + 1) / 2.;
    py = b[1] + (b[3] - b[1]) * (side[i][1] + 1) / 2.;
    *x = view_x(px, py);
    *y = view_y(px, py);
}

/* Those of the sides, only when there is room between the corners. */
static bool fits(int i, const int b[4])
{
    if (i == TURN || (side[i][0] && side[i][1])) return true;
    return (float)(side[i][0] ? b[3] - b[1] : b[2] - b[0]) * view_now.zoom > dp(GRIP * 3);
}

static int nearest(void)
{
    float best = dp(GRIP);
    int which = NONE;
    for (int i = 0; i <= TURN; i++) {
        float x, y;
        place(i, found.box, &x, &y);
        float d = fmax2(fabsf(in.x - x), fabsf(in.y - y));
        if (fits(i, found.box) && d < best) { best = d; which = i; }
    }
    return which;
}

static Cursor cursor_of(int i) { return i == TURN ? CURSOR_HAND : view_cursor(side[i][0], side[i][1]); }

void handles_show(u32 layer) { chosen = last = layer; dock_dirty("canvas"); }

bool handles_mouse(const Canvas *c, bool idle)
{
    const Layer *l = canvas_layer(c);
    const char *tool = tool_current()->id;
    bool moves = !strcmp(tool, "move");
    if (strcmp(with, tool)) { with = tool; chosen = 0; }
    if (l->id != last) chosen = c->id == where && last ? l->id : 0;      /* not because of going to another canvas */
    last = l->id;
    where = c->id;
    hot = NONE;
    if (drag.on) {
        shown = true;
        hot = drag.which;
        ui_set_cursor(cursor_of(hot));
        ui_act(ui_id("handle", 0), (Rect){ 0 });
        if (l->id != drag.layer || ui_key_hit(VK_ESCAPE)) {
            if (l->id == drag.layer && drag.sent) paint_undo();
            drag.on = shown = false;
        } else pull(c);
        if (!in.down[MOUSE_LEFT]) drag.on = false;
        if (!drag.on) { snap_release(); asked.layer = 0; found.known = false; dock_dirty("canvas"); }
        return true;
    }
    if (chosen && !moves && (draft_on() || text_is_open() || pen_is_open() || !strcmp(tool, "nodes"))) chosen = 0;
    /* while something is done in another panel, nothing is in the way of seeing it */
    shown = (moves || chosen == l->id) && idle && !draft_on() && !text_is_open() && !layer_unseen(l);
    if (!shown) return false;
    look(c, l);                         /* so that it is known by the time the mouse is back */
    shown = ui_over(view_now.box);
    if (!shown) return false;
    if (chosen && !moves && ui_key_hit(VK_ESCAPE)) { chosen = 0; shown = false; return false; }
    if (!found.known || found.layer != l->id || fixed(l) || !ui_over(view_now.box)) hot = NONE;
    else hot = nearest();
    if (hot == NONE) {
        if (in.pressed[MOUSE_LEFT] && ui_over(view_now.box) && !moves) { chosen = 0; shown = false; }
        return false;
    }

    ui_set_cursor(cursor_of(hot));
    if (!ui_act(ui_id("handle", 0), view_now.box).pressed) return true;
    const int *b = found.box;
    memset(&drag, 0, sizeof drag);
    drag.on = true;
    drag.which = hot;
    drag.layer = l->id;
    drag.gesture = ui_gesture();
    memcpy(drag.box, b, sizeof drag.box);
    drag.m[1] = drag.m[2] = 1;
    double x = view_back_x(in.x, in.y), y = view_back_y(in.x, in.y);
    if (hot == TURN) drag.from = atan2(y - (b[1] + b[3]) / 2., x - (b[0] + b[2]) / 2.);
    else {                              /* it does not jump to the pointer */
        drag.gx = b[0] + (b[2] - b[0]) * (side[hot][0] + 1) / 2. - x;
        drag.gy = b[1] + (b[3] - b[1]) * (side[hot][1] + 1) / 2. - y;
    }
    return true;
}

/* ---- */

static void line(float x0, float y0, float x1, float y1)
{
    draw_line(x0, y0, x1, y1, dp(3), 0x60000000);
    draw_line(x0, y0, x1, y1, fmax2(1, dp(1)), theme.accent);
}

static void said(const Project *p)
{
    char s[80];
    if (drag.which == TURN) snprintf(s, sizeof s, "%g\xC2\xB0", drag.m[0]);
    else {
        double k = unit_px(p->unit, p->dpi);
        int d = unit_decimals(p->unit), hx = side[drag.which][0], hy = side[drag.which][1];
        if (drag.bent) {
            double px = drag.box[0] + (drag.box[2] - drag.box[0]) * (hx + 1) / 2., py = drag.box[1] + (drag.box[3] - drag.box[1]) * (hy + 1) / 2., qx = px, qy = py;
            affine_at(drag.m, px, py, &qx, &qy);
            snprintf(s, sizeof s, "%+.*f, %+.*f %s", d, (qx - px) / k, d, (qy - py) / k, unit_names[p->unit]);
        } else snprintf(s, sizeof s, "%.*f \xC3\x97 %.*f %s", d, fabs(drag.m[1]) * (drag.box[2] - drag.box[0]) / k, d, fabs(drag.m[2]) * (drag.box[3] - drag.box[1]) / k, unit_names[p->unit]);
    }
    view_note(s);
}

void handles_draw(const Project *p, const Canvas *c)
{
    const Layer *l = canvas_layer(c);
    if (!shown || (!drag.on && (!found.known || found.layer != l->id))) return;
    const int *b = drag.on ? drag.box : found.box;
    Affine a = { { 1, 0, 0, 0, 1, 0 } };
    if (drag.on) {
        a = affine_about((b[0] + b[2]) / 2., (b[1] + b[3]) / 2., drag.m[0], drag.m[1], drag.m[2]);
        a.m[2] += drag.m[3];
        a.m[5] += drag.m[4];
        if (drag.bent) memcpy(a.m, drag.m, sizeof a.m);
    }
    float x[8], y[8];
    for (int i = 0; i < 8; i++) {
        double px = b[0] + (b[2] - b[0]) * (side[i][0] + 1) / 2., py = b[1] + (b[3] - b[1]) * (side[i][1] + 1) / 2.;
        double qx = px, qy = py;
        affine_at(a.m, px, py, &qx, &qy);
        x[i] = view_x(qx, qy);
        y[i] = view_y(qx, qy);
    }
    for (int i = 0; i < 8; i += 2) line(x[i], y[i], x[(i + 2) % 8], y[(i + 2) % 8]);
    if (!fixed(l)) {
        float s = dp(GRIP);
        if (!drag.on) {
            float tx, ty;
            place(TURN, b, &tx, &ty);
            int near_ = hypotf(x[1] - tx, y[1] - ty) < hypotf(x[5] - tx, y[5] - ty) ? 1 : 5;
            line(tx, ty, x[near_], y[near_]);
            Rect r = rect(floorf(tx - s / 2), floorf(ty - s / 2), s, s);
            draw_rect(rect_inset(r, -1), s, 0xA0000000);
            draw_rect(r, s / 2, hot == TURN ? theme.accent : 0xFFFFFFFF);
        }
        for (int i = 0; i < 8; i++) {
            if (!drag.on && !fits(i, b)) continue;
            Rect r = rect(floorf(x[i] - s / 2), floorf(y[i] - s / 2), s, s);
            draw_rect(rect_inset(r, -1), dp(2), 0xA0000000);
            draw_rect(r, dp(2), i == hot ? theme.accent : 0xFFFFFFFF);
        }
    }
    if (drag.on) said(p);
}
