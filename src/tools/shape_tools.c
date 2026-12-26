/* Rectangles, ellipses, stars and lines that are vector layers. What is drawn is seen as it will be from the beginning. */
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "canvas/snap.h"
#include "canvas/view.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "doc/shape.h"
#include "i18n/lang.h"
#include "tools/sections.h"
#include "tools/tool.h"
#include "tools/vector.h"

typedef enum { BOX, OVAL, STAR, LINE, SHAPES } Kind;
static const char *const names[SHAPES] = { "vector.rect", "vector.ellipse", "vector.star", "vector.line.name" };
static int tips = 5;
static double inner = 45;
static bool pointed = true;             /* a star, and not a polygon */

static struct { bool on; Kind kind; double x0, y0, x1, y1; float sx, sy; u32 layer, gesture; } drag;
/* The last star: while nobody touched it, it can have other tips. */
static struct { u32 layer; Form *f; double x, y, r, angle; } last;

static void place(const ToolEvent *e, double *x, double *y)
{
    const Canvas *c = project_canvas();
    float px = e->x, py = e->y;
    if (assist.snap && c) { snap_ignore_layer(drag.layer); snap_point(c, view_reach(assist.range), &px, &py); snap_ignore_layer(0); }
    SnapHold h = snap_hold();
    /* on whole pixels its edges are clean, unless something else holds it */
    *x = h.point || h.on[0] ? px : floor(px + .5);
    *y = h.point || h.on[1] ? py : floor(py + .5);
}

static Form *drawn(void)
{
    double k = project_current()->aspect, x0 = drag.x0 * k, x1 = drag.x1 * k, y0 = drag.y0, y1 = drag.y1, dx = x1 - x0, dy = y1 - y0, r = hypot(dx, dy);
    if (!(k > 0)) return NULL;
    if (drag.kind == LINE) {
        if (in.shift) { double a = floor(atan2(dy, dx) * 12 / IRO_PI + .5) * IRO_PI / 12; dx = cos(a) * r; dy = sin(a) * r; }
        if (r < .5) return NULL;
        return shape_line(in.alt ? x0 - dx : x0, in.alt ? y0 - dy : y0, x0 + dx, y0 + dy);
    }
    if (drag.kind == STAR) {
        double a = atan2(dy, dx) * 180 / IRO_PI + 90;
        if (in.shift) a = floor(a / 15 + .5) * 15;
        if (r < .5) return NULL;
        last.x = x0; last.y = y0; last.r = r; last.angle = a;
        return shape_star(x0, y0, r, tips, pointed ? inner / 100 : 1, a);
    }
    if (in.shift) { double s = fmax(fabs(dx), fabs(dy)); dx = dx < 0 ? -s : s; dy = dy < 0 ? -s : s; }
    x1 = x0 + dx; y1 = y0 + dy;
    if (in.alt) { x0 -= dx; y0 -= dy; }
    if (fabs(x1 - x0) < .5 || fabs(y1 - y0) < .5) return NULL;
    return (drag.kind == BOX ? shape_box : shape_ellipse)(fmin(x0, x1), fmin(y0, y1), fmax(x0, x1), fmax(y0, y1));
}

static void down(const ToolEvent *e, void *user)
{
    if (!project_canvas()) return;
    memset(&drag, 0, sizeof drag);
    drag.on = true;
    drag.kind = (Kind)(intptr_t)user;
    drag.gesture = 0xA0000000u | (doc_new_id() & 0xFFFFFFF);       /* all of it is undone at once */
    drag.sx = e->sx;
    drag.sy = e->sy;
    place(e, &drag.x0, &drag.y0);
}

static void move(const ToolEvent *e, void *user)
{
    (void)user;
    if (!drag.on || !project_canvas()) return;
    if (!drag.layer && hypotf(e->sx - drag.sx, e->sy - drag.sy) < dp(3)) return;
    place(e, &drag.x1, &drag.y1);
    Form *f = drawn();
    if (!f) return;
    Origin o = vector_next(drag.kind == LINE);
    if (drag.kind == STAR) { form_free(last.f); last.f = form_ref(f); }
    drag.layer = vector_put(drag.layer, &o, f, tr(drag.kind == STAR && !pointed ? "vector.polygon" : names[drag.kind]), drag.gesture);
    if (drag.kind == STAR) last.layer = drag.layer;
}

static void up(const ToolEvent *e, void *user) { (void)e; (void)user; drag.on = false; }

static void over(const ToolEvent *e, bool here, void *user)
{
    (void)e; (void)user;
    if (!drag.on) {
        if (here && assist.snap && project_canvas()) { float x = view_back_x(in.x, in.y), y = view_back_y(in.x, in.y); snap_point(project_canvas(), view_reach(assist.range), &x, &y); } else snap_release();
        return;
    }
    if (ui_key_hit(VK_ESCAPE)) { if (drag.layer) paint_undo(); drag.on = false; return; }
    if (!drag.layer) return;
    const Project *p = project_current();
    Form *f = drawn();
    double m[9], b[4];
    char s[120];
    if (!f) return;
    vector_plane(m);
    vector_draw(f, vector_next(drag.kind == LINE).round, m, theme.accent);
    if (form_box(f, b) || drag.kind == LINE) {
        if (drag.kind == LINE) {
            const double *u = f->node[0].p[NODE_AT], *v = f->node[1].p[NODE_AT];
            snprintf(s, sizeof s, "%s   %.1f\xC2\xB0", guides_text(p, hypot(v[0] - u[0], v[1] - u[1])), atan2(u[1] - v[1], v[0] - u[0]) * 180 / IRO_PI);
        } else if (drag.kind == STAR) snprintf(s, sizeof s, "R %s", guides_text(p, last.r));
        else {
            snprintf(s, sizeof s, "%s \xC3\x97 ", guides_text(p, (b[2] - b[0]) / p->aspect));
            size_t n = strlen(s);
            snprintf(s + n, sizeof s - n, "%s", guides_text(p, b[3] - b[1]));
        }
        guides_label(s);
    }
    form_free(f);
}

static void leave(void *user) { (void)user; drag.on = false; snap_release(); }

/* The one that was just drawn, with the tips there are now. */
static void again(void)
{
    const Layer *l = vector_layer();
    if (!l || !last.f || l->id != last.layer || !form_same(origin_shape(l->origin), last.f)) return;
    Form *f = shape_star(last.x, last.y, last.r, tips, pointed ? inner / 100 : 1, last.angle);
    f->id = origin_shape(l->origin)->id;
    form_free(last.f);
    last.f = form_ref(f);
    edit_do((Edit){ .kind = EDIT_LETTER_PUT, .layer = l->id, .form = f, .gesture = ui_gesture() });
}

static float options(Rect r, void *user)
{
    Kind k = (Kind)(intptr_t)user;
    float y = r.y0;
    if (k == STAR) {
        const char *what[2] = { tr("vector.star"), tr("vector.polygon") };
        int v = !pointed;
        bool changed = false;
        if (segments(ui_id("star", 0), cut_top(&r, dp(BUTTON_H)), what, 2, &v, 0)) { pointed = !v; changed = true; }
        cut_top(&r, dp(ROW_GAP));
        Values f = values(&r, 2);
        double n = tips;
        if (value_next(&f, ui_id("tips", 0), tr(pointed ? "vector.tips" : "guide.sides"), &n, 3, 1000, false, "")) { tips = (int)floor(n + .5); changed = true; }
        if (pointed) changed |= value_next(&f, ui_id("inner", 0), tr("vector.inner"), &inner, 1, 99, false, " %");
        if (changed) again();
    }
    vector_options(&r, k == LINE);
    section_magnet(&r);
    section_help(&r, k == LINE ? "vector.hint.line" : k == STAR ? "vector.hint.star" : "vector.hint.box");
    return r.y0 - y;
}

void tool_shape_register(void)
{
    static const struct { const char *id, *name; int key; } all[SHAPES] = { { "shape-rect", "tool.shape.rect", 'R' }, { "shape-ellipse", "tool.shape.ellipse", 'C' }, { "shape-star", "tool.shape.star", 'K' }, { "shape-line", "tool.shape.line", 'J' } };
    for (int i = 0; i < SHAPES; i++) {
        Tool t = { .family = TOOLS_VECTORS, .key = all[i].key, .cursor = CURSOR_CROSS, .down = down, .move = move, .up = up, .over = over, .leave = leave, .options = options, .user = (void *)(intptr_t)i };
        str_copy(t.id, sizeof t.id, all[i].id);
        str_copy(t.name, sizeof t.name, all[i].name);
        str_copy(t.icon, sizeof t.icon, all[i].id);
        tool_add(&t);
    }
}
