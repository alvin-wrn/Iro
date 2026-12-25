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

static struct { bool on; int which; u32 layer, gesture; int box[4]; double gx, gy, from, m[5]; bool sent; } drag;
static bool shown;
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
    if (hx && hy && even) {
        sx = sy = ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy);
        sx = sy = least(sx, fmin(w, h));
    } else {
        if (hx) sx = least((x - ax) / dx, w);
        if (hy) sy = least((y - ay) / dy, h);
    }
    return (Stretch){ sx, sy, (ax - cx) * (1 - sx), (ay - cy) * (1 - sy) };
}

static void send(const double m[5])
{
    static const double same[5] = { 0, 1, 1, 0, 0 };
    if (!memcmp(drag.m, m, sizeof drag.m) || (!drag.sent && !memcmp(m, same, sizeof same))) return;
    memcpy(drag.m, m, sizeof drag.m);
    drag.sent = true;
    Edit e = { .kind = EDIT_LAYER_SCALE, .layer = drag.layer, .b = 1, .gesture = drag.gesture };
    memcpy(e.m, m, sizeof drag.m);
    edit_do(e);
}

static void pull(const Canvas *c)
{
    const int *b = drag.box;
    double x = view_back_x(in.x) + drag.gx, y = view_back_y(in.y) + drag.gy, line, m[5] = { 0, 1, 1, 0, 0 };
    if (drag.which == TURN) {
        double a = (atan2(view_back_y(in.y) - (b[1] + b[3]) / 2., view_back_x(in.x) - (b[0] + b[2]) / 2.) - drag.from) * 180 / IRO_PI;
        double near_ = floor(a / 45 + .5) * 45;
        if (in.shift) a = floor(a / 15 + .5) * 15;
        else if (assist.snap && fabs(a - near_) < 1.5) a = near_;
        a -= 360 * floor((a + 180) / 360);
        m[0] = floor(a * 10 + .5) / 10;
        send(m);
        return;
    }
    int hx = side[drag.which][0], hy = side[drag.which][1];
    double reach = view_reach(assist.range);
    bool even = !in.shift;
    Stretch s = handles_stretch(b, hx, hy, x, y, even, in.ctrl);
    if (hx && hy && even) {             /* the corner goes along its diagonal, and the magnet acts on where it is on it */
        double cx = (b[0] + b[2]) / 2., cy = (b[1] + b[3]) / 2., w = b[2] - b[0], h = b[3] - b[1];
        double px = cx + s.dx + hx * s.sx * w / 2, py = cy + s.dy + hy * s.sy * h / 2, vx = px, vy = py;
        double ax = in.ctrl ? cx : cx - hx * w / 2, ay = in.ctrl ? cy : cy - hy * h / 2;
        if (snap_value(c, true, reach, -1, &vx, &line)) { y = ay + (vx - ax) * hy * h / (hx * w); x = vx; }
        else if (snap_value(c, false, reach, -1, &vy, &line)) { x = ax + (vy - ay) * hx * w / (hy * h); y = vy; }
    } else {
        if (hx) snap_value(c, true, reach, -1, &x, &line);
        if (hy) snap_value(c, false, reach, -1, &y, &line);
    }
    s = handles_stretch(b, hx, hy, x, y, even, in.ctrl);
    m[1] = s.sx; m[2] = s.sy; m[3] = s.dx; m[4] = s.dy;
    send(m);
}

/* ---- where they are ---- */

static void place(int i, const int b[4], float *x, float *y)
{
    float mx = view_x((b[0] + b[2]) / 2.);
    if (i == TURN) {                    /* over it; under it when there it would not be seen */
        *x = mx;
        *y = view_y(b[1]) - dp(ARM);
        if (*y < view_now.box.y0 + dp(GRIP)) *y = view_y(b[3]) + dp(ARM);
        return;
    }
    *x = view_x(b[0] + (b[2] - b[0]) * (side[i][0] + 1) / 2.);
    *y = view_y(b[1] + (b[3] - b[1]) * (side[i][1] + 1) / 2.);
}

/* Those of the sides, only when there is room between the corners. */
static bool fits(int i, const int b[4])
{
    if (i == TURN || (side[i][0] && side[i][1])) return true;
    return (side[i][0] ? view_y(b[3]) - view_y(b[1]) : view_x(b[2]) - view_x(b[0])) > dp(GRIP * 3);
}

static Cursor cursor_of(int i)
{
    if (i == TURN) return CURSOR_HAND;
    if (!side[i][0]) return CURSOR_NS;
    if (!side[i][1]) return CURSOR_WE;
    return side[i][0] == side[i][1] ? CURSOR_NWSE : CURSOR_NESW;
}

bool handles_mouse(const Canvas *c, bool idle)
{
    const Layer *l = canvas_layer(c);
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
    shown = in.alt && !in.ctrl && idle && !draft_on() && !text_is_open() && ui_over(view_now.box) && !l->hidden;
    if (!shown) return false;
    look(c, l);
    if (!found.known || found.layer != l->id || fixed(l)) return false;
    float best = dp(GRIP);
    for (int i = 0; i <= TURN; i++) {
        float x, y;
        place(i, found.box, &x, &y);
        float d = fmax2(fabsf(in.x - x), fabsf(in.y - y));
        if (fits(i, found.box) && d < best) { best = d; hot = i; }
    }
    if (hot == NONE) return false;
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
    double x = view_back_x(in.x), y = view_back_y(in.y);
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
        int d = unit_decimals(p->unit);
        snprintf(s, sizeof s, "%.*f \xC3\x97 %.*f %s", d, fabs(drag.m[1]) * (drag.box[2] - drag.box[0]) / k, d, fabs(drag.m[2]) * (drag.box[3] - drag.box[1]) / k, unit_names[p->unit]);
    }
    const Rect v = view_now.box;
    float w = text_dp(FONT_REGULAR, TEXT_SMALL, s) + dp(12), h = dp(20);
    Rect r = rect(floorf(fmax2(v.x0, fmin2(in.x + dp(16), v.x1 - w))), floorf(fmax2(v.y0, fmin2(in.y + dp(18), v.y1 - h))), w, h);
    draw_rect(r, dp(3), theme.popup);
    draw_text(r, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.text, s);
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
    }
    float x[8], y[8];
    for (int i = 0; i < 8; i++) {
        double px = b[0] + (b[2] - b[0]) * (side[i][0] + 1) / 2., py = b[1] + (b[3] - b[1]) * (side[i][1] + 1) / 2.;
        x[i] = view_x(a.m[0] * px + a.m[1] * py + a.m[2]);
        y[i] = view_y(a.m[3] * px + a.m[4] * py + a.m[5]);
    }
    for (int i = 0; i < 8; i += 2) line(x[i], y[i], x[(i + 2) % 8], y[(i + 2) % 8]);
    if (!fixed(l)) {
        float s = dp(GRIP);
        for (int i = 0; i < 8; i++) {
            if (!drag.on && !fits(i, b)) continue;
            Rect r = rect(floorf(x[i] - s / 2), floorf(y[i] - s / 2), s, s);
            draw_rect(rect_inset(r, -1), dp(2), 0xA0000000);
            draw_rect(r, dp(2), i == hot ? theme.accent : 0xFFFFFFFF);
        }
        if (!drag.on) {
            float tx, ty;
            place(TURN, b, &tx, &ty);
            line(tx, ty, tx, ty < view_y(b[1]) ? view_y(b[1]) - s / 2 : view_y(b[3]) + s / 2);
            Rect r = rect(floorf(tx - s / 2), floorf(ty - s / 2), s, s);
            draw_rect(rect_inset(r, -1), s, 0xA0000000);
            draw_rect(r, s / 2, hot == TURN ? theme.accent : 0xFFFFFFFF);
        }
    }
    if (drag.on) said(p);
}
