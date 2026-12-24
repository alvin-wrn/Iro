#include "canvas/view.h"
#include "canvas/assist.h"

View view_now = { .zoom = 1, .ax = 1 };

static bool hand;
void view_hand(bool on) { if (hand != on) { hand = on; ui_dirty_all(); } }
bool view_has_hand(void) { return hand; }

typedef struct { u32 id; float zoom, ox, oy; } Kept;
static VEC(Kept) kept;
static u32 current;             /* the canvas being seen */

static const Canvas *seen(void)
{
    const Canvas *c = project_canvas();
    return c && c->id == current ? c : NULL;
}

static void keep_near(const Canvas *c)
{
    float m = dp(48), w = (float)c->w * view_now.zoom * view_now.ax, h = (float)c->h * view_now.zoom;
    view_now.ox = floorf(fclamp(view_now.ox, m - w, rect_w(view_now.box) - m) + .5f);
    view_now.oy = floorf(fclamp(view_now.oy, m - h, rect_h(view_now.box) - m) + .5f);
}

static void fit(const Canvas *c)
{
    float m = dp(24);
    View *v = &view_now;
    v->zoom = fclamp(fmin2((rect_w(v->box) - 2 * m) / ((float)c->w * v->ax), (rect_h(v->box) - 2 * m) / (float)c->h), .01f, 1);
    v->ox = floorf((rect_w(v->box) - (float)c->w * v->zoom * v->ax) / 2);
    v->oy = floorf((rect_h(v->box) - (float)c->h * v->zoom) / 2);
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
        float mid = rect_w(box) / 2;
        view_now.ox = mid - (mid - view_now.ox) * ax / view_now.ax;
        view_now.ax = ax;
    }
    view_now.box = box;
    if (c->id == current) { if (moved) keep_near(c); return; }
    if (current) {
        Kept *k = find(current);
        if (!k) { Kept n = { .id = current }; vec_push(&kept, n); k = &kept.v[kept.n - 1]; }
        k->zoom = view_now.zoom;
        k->ox = view_now.ox;
        k->oy = view_now.oy;
    }
    current = c->id;
    const Project *p = project_current();
    for (int i = kept.n - 1; i >= 0; i--) if (project_find(p, kept.v[i].id) < 0) vec_remove(&kept, i);
    const Kept *k = find(current);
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
