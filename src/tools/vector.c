#include "tools/vector.h"
#include "app/commands.h"
#include "canvas/view.h"
#include "doc/edit.h"
#include "doc/shape.h"
#include "doc/transform.h"
#include "i18n/lang.h"
#include "tools/color.h"
#include "tools/tool.h"
#include "ui/values.h"

static struct { bool fill, line; double width, round; u32 ink; LineCap cap; LineJoin join; } set = { true, false, 4, 0, 0xFF000000, CAP_FLAT, JOIN_MITER };
/* The colour of that layer goes with the one in use, since it was taken here. */
static struct { u32 layer; bool ink; } target;

const Layer *vector_layer(void)
{
    const Canvas *c = project_canvas();
    return c && origin_shape(canvas_layer(c)->origin) ? canvas_layer(c) : NULL;
}

void vector_plane(double m[9])
{
    const Project *p = project_current();
    const double is[9] = { 1 / (p && p->aspect > 0 ? p->aspect : 1), 0, 0, 0, 1, 0 };
    memcpy(m, is, sizeof is);
}

Origin vector_next(bool open)
{
    bool fill = set.fill && !open, line = set.line || !fill;
    Origin o = { .kind = ORIGIN_SHAPE, .color = fill ? color_rgb() : 0, .ink = fill ? set.ink : color_rgb(), .line = line ? set.width : 0, .round = set.round, .cap = set.cap, .join = set.join };
    vector_plane(o.m);
    return o;
}

u32 vector_put(u32 layer, const Origin *like, Form *f, const char *name, u32 gesture)
{
    bool made = !layer;
    if (made) { layer = doc_new_id(); target.layer = 0; }
    Edit e = { .kind = EDIT_LAYER_ORIGIN, .layer = layer, .a = 1, .gesture = gesture, .origin = shape_origin(like, f, name) };
    form_free(f);
    edit_do(e);
    return layer;
}

bool vector_back(const double m[9], double x, double y, double *u, double *v)
{
    Affine a, back;
    memcpy(a.m, m, sizeof a.m);
    return affine_invert(&a, &back) && affine_at(back.m, x, y, u, v);
}

void vector_draw(const Form *f, double round, const double m[9], u32 color)
{
    static Path p;
    Form *seen = shape_rounded(f, round);
    double big = fmax(hypot(m[0], m[3]), hypot(m[1], m[4])) * view_now.zoom;
    path_reset(&p, (float)(.25 / fmax(big, 1e-6)));
    form_outline(seen, &p);
    form_free(seen);
    const Rect b = view_now.box;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < p.sub.n; i++) {
        const Sub s = p.sub.v[i];
        float ax = 0, ay = 0;
        bool had = false;
        for (int k = 0; k < s.n + s.closed; k++) {
            const Pt q = p.pt.v[s.first + k % s.n];
            double x, y;
            if (!affine_at(m, q.x, q.y, &x, &y)) { had = false; continue; }
            float bx = view_x(x, y), by = view_y(x, y);
            bool out = !had || fmax2(ax, bx) < b.x0 || fmin2(ax, bx) > b.x1 || fmax2(ay, by) < b.y0 || fmin2(ay, by) > b.y1;
            if (!out) draw_line(ax, ay, bx, by, pass ? fmax2(1, dp(1)) : dp(2.5f), pass ? color : 0x50000000);
            ax = bx;
            ay = by;
            had = true;
        }
    }
}

void vector_knob(double x, double y, float size, bool round, u32 color)
{
    float r = dp(size), sx = view_x(x, y), sy = view_y(x, y);
    draw_rect((Rect){ sx - r - 1, sy - r - 1, sx + r + 1, sy + r + 1 }, round ? r + 1 : 1, 0xB0000000);
    draw_rect((Rect){ sx - r, sy - r, sx + r, sy + r }, round ? r : 0, color);
}

void vector_pass_keys(void)
{
    while (in.nkeys) {
        int vk = in.keys[0];
        ui_key_hit(vk);
        if (!command_key(vk, in.ctrl, in.shift) && !in.ctrl && !in.shift) tool_key(vk);
    }
}

/* ---- properties ---- */

static void change(const Layer *l, const Origin *o)
{
    if (l) edit_do((Edit){ .kind = EDIT_LAYER_ORIGIN, .layer = l->id, .a = 1, .gesture = ui_gesture(), .origin = origin_new(o, NULL) });
    ui_dirty_all();
}

static void follow(void)
{
    const Layer *l = vector_layer();
    if (!target.layer || !l || l->id != target.layer || tool_current()->family != TOOLS_VECTORS) { target.layer = 0; return; }
    Origin o = *l->origin;
    if (target.ink) o.ink = set.ink = color_rgb(); else o.color = color_rgb();
    change(l, &o);
}

static bool swatch(int n, Rect *row, u32 color, bool on, bool taken)
{
    Rect r = cut_right(row, dp(30)), box = rect_inset(r, dp(3));
    if (taken) draw_rect(rect_inset(box, -dp(2)), dp(4), theme.accent);
    if (on) draw_rect(box, dp(2), color | 0xFF000000); else draw_rect(box, dp(2), theme.raised);
    ui_tip(ui_id("swatch", n), r, tr("vector.swatch"));
    return ui_act(ui_id("swatch", n), r).clicked;
}

void vector_options(Rect *r, bool open)
{
    const Layer *l = vector_layer();
    Origin o = l ? *l->origin : vector_next(open);
    bool fill = l ? o.color >> 24 != 0 : set.fill, line = l ? o.line > 0 : o.line > 0, changed = false, ours = l && target.layer == l->id;
    if (l || !open) {
        Rect row = cut_top(r, dp(ROW_H));
        if (swatch(0, &row, o.color, fill, ours && !target.ink)) {
            if (!l) { set.fill = true; ui_dirty_all(); }
            else if (!fill) { o.color = color_rgb(); changed = true; }
            else { target.layer = 0; color_set_rgb(o.color); target.layer = l->id; target.ink = false; color_on_change(follow); ui_dirty_all(); }
        }
        if (toggle(ui_id("fill", 0), row, tr("vector.fill"), &fill)) {
            set.fill = fill;
            o.color = fill ? color_rgb() : 0;
            if (!l && !fill) set.line = true;           /* or there would be nothing to be seen */
            changed = true;
        }
    }
    Rect row = cut_top(r, dp(ROW_H));
    if (swatch(1, &row, o.ink, line, ours && target.ink)) {
        if (!l) { set.ink = color_rgb(); ui_dirty_all(); }
        else if (!line) { o.line = set.width; o.ink = color_rgb(); changed = true; }
        else { target.layer = 0; color_set_rgb(o.ink); target.layer = l->id; target.ink = true; color_on_change(follow); ui_dirty_all(); }
    }
    if (toggle(ui_id("line", 0), row, tr("vector.line"), &line)) {
        set.line = line;
        if (!l && !line) set.fill = true;
        o.line = line ? set.width : 0;
        if (line && !(o.ink >> 24)) o.ink = set.ink;
        changed = true;
    }
    cut_top(r, dp(ROW_GAP));
    Values f = values(r, 2);
    if (line) {
        double w = o.line;
        if (value_next(&f, ui_id("width", 0), tr("vector.width"), &w, .01, 1e5, true, " px")) { o.line = set.width = w; changed = true; }
    }
    if (value_next(&f, ui_id("round", 0), tr("vector.round"), &o.round, 0, 1e5, true, " px")) { set.round = o.round; changed = true; }
    if (line) {
        static const char *const icons[6] = { "cap-flat", "cap-round", "cap-square", "join-miter", "join-round", "join-bevel" };
        Rect at = cut_top(r, dp(ROW_H));
        for (int i = 0; i < 6; i++) {
            bool on = i < 3 ? (int)o.cap == i : (int)o.join == i - 3;
            char tip[32];
            snprintf(tip, sizeof tip, "vector.%s", icons[i]);
            if (i == 3) cut_left(&at, dp(10));
            if (icon_button(ui_id("end", i), cut_left(&at, dp(26)), icons[i], tr(tip), on)) {
                if (i < 3) o.cap = set.cap = (LineCap)i; else o.join = set.join = (LineJoin)(i - 3);
                changed = true;
            }
            cut_left(&at, dp(2));
        }
        cut_top(r, dp(ROW_GAP));
    }
    if (changed) change(l, &o);
}
