#include "canvas/view.h"
#include "canvas/assist.h"

View view_now = { .zoom = 1, .ax = 1, .c = 1 };

static bool hand;
void view_hand(bool on) { if (hand != on) { hand = on; ui_dirty_all(); } }
bool view_has_hand(void) { return hand; }

typedef struct { u32 id; float zoom, ox, oy, angle; } Kept;
static VEC(Kept) kept;
static u32 current;             /* the canvas being seen */

static const Canvas *seen(void)
{
    const Canvas *c = project_canvas();
    return c && c->id == current ? c : NULL;
}

static void turn(float degrees)
{
    degrees -= 360 * ceilf((degrees - 180) / 360);
    view_now.angle = degrees;
    float quarter = floorf(degrees / 90 + .5f);
    if (degrees == quarter * 90) {      /* exactly, so that each pixel falls on one of the screen */
        int q = (int)quarter & 3;
        view_now.c = q == 0 ? 1 : q == 2 ? -1 : 0;
        view_now.s = q == 1 ? 1 : q == 3 ? -1 : 0;
    } else {
        view_now.c = cosf(degrees * IRO_PI / 180);
        view_now.s = sinf(degrees * IRO_PI / 180);
    }
}

/* What the picture takes up, from where its corner is. */
static Rect extent(const Canvas *c)
{
    const View *v = &view_now;
    float w = (float)c->w * v->zoom * v->ax, h = (float)c->h * v->zoom;
    float x[3] = { w * v->c, -h * v->s, w * v->c - h * v->s }, y[3] = { w * v->s, h * v->c, w * v->s + h * v->c };
    Rect r = { 0, 0, 0, 0 };
    for (int i = 0; i < 3; i++) { r.x0 = fmin2(r.x0, x[i]); r.x1 = fmax2(r.x1, x[i]); r.y0 = fmin2(r.y0, y[i]); r.y1 = fmax2(r.y1, y[i]); }
    return r;
}

static void keep_near(const Canvas *c)
{
    float m = dp(48);
    Rect e = extent(c);
    view_now.ox = floorf(fclamp(view_now.ox, m - e.x1, rect_w(view_now.box) - m - e.x0) + .5f);
    view_now.oy = floorf(fclamp(view_now.oy, m - e.y1, rect_h(view_now.box) - m - e.y0) + .5f);
}

static void fit(const Canvas *c)
{
    float m = dp(24);
    View *v = &view_now;
    v->zoom = 1;
    Rect e = extent(c);
    v->zoom = fclamp(fmin2((rect_w(v->box) - 2 * m) / rect_w(e), (rect_h(v->box) - 2 * m) / rect_h(e)), .01f, 1);
    e = extent(c);
    v->ox = floorf((rect_w(v->box) - rect_w(e)) / 2 - e.x0);
    v->oy = floorf((rect_h(v->box) - rect_h(e)) / 2 - e.y0);
}

static Kept *find(u32 id)
{
    for (int i = 0; i < kept.n; i++) if (kept.v[i].id == id) return &kept.v[i];
    return NULL;
}

void view_place(const Canvas *c, Rect box)
{
    float ax = assist.aspect && project_current() ? (float)project_current()->aspect : 1;
    bool moved = memcmp(&view_now.box, &box, sizeof box) != 0 || ax != view_now.ax;
    if (ax != view_now.ax) {            /* the middle stays in the middle */
        float mx = (view_now.box.x0 + view_now.box.x1) / 2, my = (view_now.box.y0 + view_now.box.y1) / 2;
        float x = view_back_x(mx, my), y = view_back_y(mx, my);
        view_now.ax = ax;
        view_now.ox += mx - view_x(x, y);
        view_now.oy += my - view_y(x, y);
    }
    view_now.box = box;
    if (c->id == current) { if (moved) keep_near(c); return; }
    if (current) {
        Kept *k = find(current);
        if (!k) { Kept n = { .id = current }; vec_push(&kept, n); k = &kept.v[kept.n - 1]; }
        k->zoom = view_now.zoom;
        k->ox = view_now.ox;
        k->oy = view_now.oy;
        k->angle = view_now.angle;
    }
    current = c->id;
    const Project *p = project_current();
    for (int i = kept.n - 1; i >= 0; i--) if (project_find(p, kept.v[i].id) < 0) vec_remove(&kept, i);
    const Kept *k = find(current);
    turn(k ? k->angle : 0);
    if (k) { view_now.zoom = k->zoom; view_now.ox = k->ox; view_now.oy = k->oy; keep_near(c); }
    else fit(c);
    ui_dirty_all();
}

void view_pan(float dx, float dy)
{
    const Canvas *c = seen();
    if (!c) return;
    view_now.ox += dx;
    view_now.oy += dy;
    keep_near(c);
    ui_dirty_all();
}

void view_zoom(float k, float sx, float sy)
{
    const Canvas *c = seen();
    if (!c) return;
    View *v = &view_now;
    float z = fclamp(v->zoom * k, .01f, 64), px = sx - v->box.x0, py = sy - v->box.y0;
    if (fabsf(z - 1) < .04f) z = 1;
    v->ox = px - (px - v->ox) * z / v->zoom;
    v->oy = py - (py - v->oy) * z / v->zoom;
    v->zoom = z;
    keep_near(c);
    ui_dirty_all();
}

void view_zoom_center(float k) { view_zoom(k, (view_now.box.x0 + view_now.box.x1) / 2, (view_now.box.y0 + view_now.box.y1) / 2); }
void view_actual_size(void) { view_zoom_center(1 / view_now.zoom); }

void view_fit(void)
{
    const Canvas *c = seen();
    if (!c || rect_empty(view_now.box)) return;
    fit(c);
    ui_dirty_all();
}

void view_home(void)
{
    turn(0);
    view_fit();
}

static void middle(float degrees)       /* the middle of the view is still there */
{
    const Canvas *c = seen();
    if (!c) return;
    View *v = &view_now;
    float mx = (v->box.x0 + v->box.x1) / 2, my = (v->box.y0 + v->box.y1) / 2, x = view_back_x(mx, my), y = view_back_y(mx, my);
    turn(degrees);
    v->ox += mx - view_x(x, y);
    v->oy += my - view_y(x, y);
    keep_near(c);
    ui_dirty_all();
}

void view_straight(void) { middle(0); }

static void again(const View *was)
{
    view_now.zoom = was->zoom;
    view_now.ox = was->ox;
    view_now.oy = was->oy;
    turn(was->angle);
}

void view_turn_from(const View *was, float degrees)
{
    again(was);
    middle(was->angle + degrees);
}

void view_zoom_from(const View *was, float k, float sx, float sy)
{
    again(was);
    view_zoom(k, sx, sy);
}

Cursor view_cursor(double dx, double dy)
{
    static const Cursor way[4] = { CURSOR_WE, CURSOR_NWSE, CURSOR_NS, CURSOR_NESW };
    double a = atan2(dx * view_now.s + dy * view_now.c, dx * view_now.c - dy * view_now.s);
    return way[(int)floor(a / (IRO_PI / 4) + .5) & 3];
}

void view_note(const char *s)
{
    const Rect v = view_now.box;
    float w = text_dp(FONT_REGULAR, TEXT_SMALL, s) + dp(12), h = dp(20);
    Rect r = rect(floorf(fmax2(v.x0, fmin2(in.x + dp(16), v.x1 - w))), floorf(fmax2(v.y0, fmin2(in.y + dp(18), v.y1 - h))), w, h);
    draw_rect(r, dp(3), theme.popup);
    draw_text(r, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.text, s);
}
