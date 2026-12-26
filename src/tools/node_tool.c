/* Changes the nodes of a vector layer where they are, on the canvas. */
#include "canvas/assist.h"
#include "canvas/snap.h"
#include "canvas/view.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "doc/shape.h"
#include "doc/transform.h"
#include "i18n/lang.h"
#include "tools/sections.h"
#include "tools/tool.h"
#include "tools/vector.h"

#define KEYBOARD str_hash("nodes keyboard")

static VEC(u32) on;                     /* the ids of those that are chosen */
static u32 whose;                       /* of which layer */
static struct { Form *f; u32 layer, ticket; } ahead;        /* what was sent and is not back yet */
static struct { enum { NOTHING, NODES, PULL, BEND, FRAME } what; bool moved; Form *from; int node, part; double x, y, t; float sx, sy; } held;

/* A drawing, or a text that goes along a curve or inside of one. */
static const Layer *drawn_layer(void)
{
    const Canvas *c = project_canvas();
    return c && origin_drawn(canvas_layer(c)->origin) ? canvas_layer(c) : NULL;
}

static bool is_on(u32 id) { for (int i = 0; i < on.n; i++) if (on.v[i] == id) return true; return false; }
static void only(u32 id) { on.n = 0; vec_push(&on, id); }
static void turn(u32 id) { for (int i = 0; i < on.n; i++) if (on.v[i] == id) { vec_remove(&on, i); return; } vec_push(&on, id); }
static bool apart(const FormNode *n, int part) { return n->p[part][0] != n->p[NODE_AT][0] || n->p[part][1] != n->p[NODE_AT][1]; }

static void rest(void)
{
    form_free(held.from);
    memset(&held, 0, sizeof held);
    snap_release();
}

/* As it is, or as it will be in a moment. */
static const Form *now(const Layer *l)
{
    if (ahead.f && (ahead.layer != l->id || paint_landed(ahead.ticket))) { form_free(ahead.f); ahead.f = NULL; }
    if (whose != l->id) { whose = l->id; on.n = 0; rest(); }
    return ahead.f ? ahead.f : origin_drawn(l->origin);
}

static void put(const Layer *l, Form *f)
{
    form_free(ahead.f);
    ahead.f = form_ref(f);
    ahead.layer = l->id;
    edit_do((Edit){ .kind = EDIT_LETTER_PUT, .layer = l->id, .form = f, .gesture = ui_gesture() });
    ahead.ticket = paint_ticket();
    ui_dirty_all();
}

static bool spot(const Layer *l, const double p[2], float *x, float *y)
{
    double u, v;
    if (!affine_at(l->origin->m, p[0], p[1], &u, &v)) return false;
    *x = view_x(u, v);
    *y = view_y(u, v);
    return true;
}

/* What pulls from those that are chosen goes first. */
static int under(const Layer *l, const Form *f, int *part)
{
    float best = dp(8), x, y;
    int at = -1;
    for (int pass = 0; pass < 2 && at < 0; pass++) for (int i = 0; i < f->nodes; i++) for (int k = 0; k < 3; k++) {
        if ((k == NODE_AT) != pass || (!pass && (!is_on(f->node[i].id) || !apart(&f->node[i], k))) || !spot(l, f->node[i].p[k], &x, &y)) continue;
        float d = hypotf(x - in.x, y - in.y);
        if (d < best) { best = d; at = i; *part = k; }
    }
    return at;
}

/* The place of the curve under the pointer, if it is near it. */
static bool on_curve(const Layer *l, const Form *f, double x, double y, int *node, double *t)
{
    double p[2];
    float sx, sy;
    if (form_closest(f, x, y, node, t) > 1e6 || *node < 0) return false;
    Form *one = form_new(f);
    int at = *t > 1e-4 && *t < 1 - 1e-4 ? form_split(one, *node, *t) : *t < .5 ? *node : form_next(f, *node);
    memcpy(p, one->node[at].p[NODE_AT], sizeof p);
    form_free(one);
    return spot(l, p, &sx, &sy) && hypotf(sx - in.x, sy - in.y) < dp(6);
}

/* Another drawing that has something there; the highest. */
static const Layer *drawing_at(const Canvas *c, int x, int y)
{
    int r = imax(1, (int)(dp(3) / view_now.zoom));
    for (int i = c->layer.n - 1; i >= 0; i--) {
        const Layer *l = &c->layer.v[i];
        if (!origin_shape(l->origin) || layer_unseen(l)) continue;
        for (int dy = -r; dy <= r; dy += r) for (int dx = -r; dx <= r; dx += r) {
            int px = x + dx, py = y + dy, tx = (int)floor(px / (double)TILE), ty = (int)floor(py / (double)TILE);
            const Block *b = store_get(l->store, tx, ty);
            if (b && b->px[(py - ty * TILE) * TILE + px - tx * TILE] >> 24) return l;
        }
    }
    return NULL;
}

static void down(const ToolEvent *e, void *user)
{
    (void)user;
    const Canvas *c = project_canvas();
    const Layer *l = drawn_layer();
    if (!c) return;
    ui_set_focus(KEYBOARD);
    rest();
    held.sx = e->sx;
    held.sy = e->sy;
    held.what = FRAME;
    if (!l || layer_still(l)) return;
    const Form *f = now(l);
    int part = NODE_AT, i = under(l, f, &part), before;
    double x, y, t;
    if (!vector_back(l->origin->m, e->x, e->y, &x, &y)) return;
    held.x = x;
    held.y = y;
    bool twice = in.clicks == 2;
    if (i >= 0) {
        u32 id = f->node[i].id;
        held.node = i;
        held.part = part;
        if (part != NODE_AT) held.what = PULL;
        else if (twice || in.alt) {
            Form *n = form_new(f);
            form_set_smooth(n, i, !form_smooth(f, i));
            only(id);
            put(l, n);
            held.what = NOTHING;
            return;
        } else {
            held.what = NODES;
            if (in.shift) { turn(id); if (!is_on(id)) held.what = NOTHING; } else if (!is_on(id)) only(id);
        }
    } else if (on_curve(l, f, x, y, &before, &t)) {
        if (twice && t > .001 && t < .999) {
            Form *n = form_new(f);
            only(n->node[form_split(n, before, t)].id);
            put(l, n);
            held.what = NOTHING;
            return;
        }
        int next = form_next(f, before);
        held.node = before;
        held.t = fmin(.9, fmax(.1, t));
        held.what = BEND;
        if (!apart(&f->node[before], NODE_OUT) && !apart(&f->node[next], NODE_IN)) {      /* a straight side goes with both of its ends */
            held.what = NODES;
            if (!in.shift) on.n = 0;
            if (!is_on(f->node[before].id)) vec_push(&on, f->node[before].id);
            if (!is_on(f->node[next].id)) vec_push(&on, f->node[next].id);
        }
    }
    if (held.what != FRAME) held.from = form_new(f);
    ui_dirty_all();
}

static void move(const ToolEvent *e, void *user)
{
    (void)user;
    const Canvas *c = project_canvas();
    const Layer *l = drawn_layer();
    if (!c || held.what == NOTHING) return;
    if (!held.moved && hypotf(e->sx - held.sx, e->sy - held.sy) < dp(3)) return;
    held.moved = true;
    if (!l || held.what == FRAME || !held.from || l->id != whose) return;
    const double *m = l->origin->m, *w = held.from->node[held.node].p[held.what == PULL ? held.part : NODE_AT];
    double x, y, cx, cy;
    if (!vector_back(m, e->x, e->y, &x, &y)) return;
    double dx = x - held.x, dy = y - held.y;
    if (in.shift) {
        if (held.what == PULL) {        /* its angle, each 15 degrees */
            const double *o = held.from->node[held.node].p[NODE_AT];
            double hx = w[0] + dx - o[0], hy = w[1] + dy - o[1], r = hypot(hx, hy), a = floor(atan2(hy, hx) * 12 / IRO_PI + .5) * IRO_PI / 12;
            dx = o[0] + cos(a) * r - w[0];
            dy = o[1] + sin(a) * r - w[1];
        } else if (fabs(dx) > fabs(dy)) dy = 0; else dx = 0;
    }
    if (held.what != BEND && assist.snap && !in.shift && affine_at(m, w[0] + dx, w[1] + dy, &cx, &cy)) {
        float px = (float)cx, py = (float)cy;
        snap_ignore_layer(l->id);
        snap_point(c, view_reach(assist.range), &px, &py);
        snap_ignore_layer(0);
        if ((px != (float)cx || py != (float)cy) && vector_back(m, px, py, &x, &y)) { dx = x - w[0]; dy = y - w[1]; }
    }
    Form *n = form_new(held.from);
    if (held.what == PULL) form_drag(n, held.node, held.part, w[0] + dx, w[1] + dy, in.alt);
    else if (held.what == BEND) {       /* the place that was taken stays under the pointer */
        int next = form_next(n, held.node);
        double t = held.t, u = 1 - t, a = 3 * u * u * t, b = 3 * u * t * t, k = a * u + b * t;
        const double *p = held.from->node[held.node].p[NODE_OUT], *q = held.from->node[next].p[NODE_IN];
        form_drag(n, held.node, NODE_OUT, p[0] + dx * u / k, p[1] + dy * u / k, in.alt);
        form_drag(n, next, NODE_IN, q[0] + dx * t / k, q[1] + dy * t / k, in.alt);
    } else for (int i = 0; i < n->nodes; i++) if (is_on(n->node[i].id)) {
        const double *p = held.from->node[i].p[NODE_AT];
        form_drag(n, i, NODE_AT, p[0] + dx, p[1] + dy, false);
    }
    if (form_same(now(l), n)) form_free(n); else put(l, n);
}

static void up(const ToolEvent *e, void *user)
{
    (void)user;
    const Canvas *c = project_canvas();
    const Layer *l = drawn_layer();
    if (c && held.what == FRAME) {
        if (!in.shift) on.n = 0;
        if (held.moved && l) {
            const Form *f = now(l);
            float x0 = fmin2(held.sx, e->sx), x1 = fmax2(held.sx, e->sx), y0 = fmin2(held.sy, e->sy), y1 = fmax2(held.sy, e->sy), x, y;
            for (int i = 0; i < f->nodes; i++) if (spot(l, f->node[i].p[NODE_AT], &x, &y) && x >= x0 && x <= x1 && y >= y0 && y <= y1 && !is_on(f->node[i].id)) vec_push(&on, f->node[i].id);
        } else if (!held.moved) {
            const Layer *other = drawing_at(c, (int)floorf(e->x), (int)floorf(e->y));
            if (other && other != l) edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = other->id });
        }
    }
    rest();
    ui_dirty_all();
}

static void drop(const Layer *l, const Form *f)
{
    if (!on.n) return;
    u8 *gone = mem_alloc((size_t)f->nodes + 1);
    for (int i = 0; i < f->nodes; i++) gone[i] = is_on(f->node[i].id);
    Form *n = form_new(f);
    form_drop(n, gone);
    mem_free(gone);
    on.n = 0;
    if (n->loops) put(l, n);
    else if (l->origin->kind == ORIGIN_TEXT) {           /* the text stays, without it */
        form_free(n);
        edit_do((Edit){ .kind = EDIT_LAYER_ORIGIN, .layer = l->id, .a = 1, .origin = origin_railed(l->origin, TEXT_FREE, NULL) });
    } else { form_free(n); edit_do((Edit){ .kind = EDIT_LAYER_DELETE, .layer = l->id }); }
}

static void smooth(const Layer *l, const Form *f, bool yes)
{
    Form *n = form_new(f);
    for (int i = 0; i < n->nodes; i++) if (is_on(n->node[i].id) && (!yes || !form_smooth(f, i))) form_set_smooth(n, i, yes);
    if (form_same(f, n)) form_free(n); else put(l, n);
}

/* The loops of those that are chosen, or all of them when none is. */
static bool in_play(const Form *f, int k)
{
    for (int i = 0; i < f->loop[k].n; i++) if (is_on(f->node[f->loop[k].first + i].id)) return true;
    return !on.n;
}

static void keys(const Layer *l, const Form *f)
{
    static const struct { int vk, x, y; } arrows[4] = { { VK_LEFT, -1, 0 }, { VK_RIGHT, 1, 0 }, { VK_UP, 0, -1 }, { VK_DOWN, 0, 1 } };
    if (on.n && (ui_key_hit(VK_DELETE) || ui_key_hit(VK_BACK))) { drop(l, f); return; }
    if (ui_key_hit(VK_ESCAPE)) { if (on.n) on.n = 0; else ui_set_focus(0); ui_dirty_all(); }
    if (in.ctrl && ui_key_hit('A')) { on.n = 0; for (int i = 0; i < f->nodes; i++) vec_push(&on, f->node[i].id); ui_dirty_all(); }
    for (int a = 0; a < 4; a++) if (on.n && ui_key_hit(arrows[a].vk)) {
        double by = in.shift ? 10 : 1, x, y, m[9];
        Form *n = form_new(f);
        memcpy(m, l->origin->m, sizeof m);
        for (int i = 0; i < n->nodes; i++) {
            const double *p = f->node[i].p[NODE_AT];
            if (is_on(n->node[i].id) && affine_at(m, p[0], p[1], &x, &y) && vector_back(m, x + arrows[a].x * by, y + arrows[a].y * by, &x, &y)) form_drag(n, i, NODE_AT, x, y, false);
        }
        put(l, n);
        return;
    }
    vector_pass_keys();
}

static void over(const ToolEvent *e, bool here, void *user)
{
    (void)e; (void)user;
    const Layer *l = drawn_layer();
    if (!l || layer_unseen(l)) { if (ui_focus() == KEYBOARD) vector_pass_keys(); return; }
    const Form *f = now(l);
    if (ui_focus() == KEYBOARD) keys(l, f);
    l = drawn_layer();
    if (!l) return;
    f = now(l);
    const Origin *o = l->origin;
    vector_draw(f, o->kind == ORIGIN_SHAPE ? o->round : 0, o->m, theme.accent);
    int part = NODE_AT, hot = here && !held.what ? under(l, f, &part) : -1;
    float ax, ay, x, y;
    for (int i = 0; i < f->nodes; i++) {
        const FormNode *n = &f->node[i];
        bool chosen = is_on(n->id);
        if (!spot(l, n->p[NODE_AT], &ax, &ay)) continue;
        for (int k = 0; k < 3 && chosen; k += 2) {
            double u, v;
            if (!apart(n, k) || !spot(l, n->p[k], &x, &y)) continue;
            draw_line(ax, ay, x, y, 1, theme.accent);
            if (affine_at(o->m, n->p[k][0], n->p[k][1], &u, &v)) vector_knob(u, v, hot == i && part == k ? 4 : 3, true, theme.accent);
        }
        if (!rect_has(view_now.box, ax, ay)) continue;
        double u, v;
        if (affine_at(o->m, n->p[NODE_AT][0], n->p[NODE_AT][1], &u, &v)) vector_knob(u, v, hot == i && part == NODE_AT ? 4.5f : 3.5f, form_smooth(f, i), chosen ? theme.accent : 0xFFFFFFFF);
    }
    if (held.what == FRAME && held.moved) draw_rect((Rect){ fmin2(held.sx, in.x), fmin2(held.sy, in.y), fmax2(held.sx, in.x), fmax2(held.sy, in.y) }, 0, color_alpha(theme.accent, .18f));
}

static void leave(void *user)
{
    (void)user;
    rest();
    on.n = 0;
    if (ui_focus() == KEYBOARD) ui_set_focus(0);
}

static float options(Rect r, void *user)
{
    (void)user;
    float top = r.y0;
    const Layer *l = drawn_layer();
    if (!l) cut_top(&r, draw_paragraph(r, TEXT_SMALL, theme.muted, tr("vector.none"), true) + dp(8));
    else {
        const Form *f = now(l);
        char s[96];
        int one = -1, open = 0;
        for (int i = 0; i < f->nodes && on.n == 1; i++) if (is_on(f->node[i].id)) one = i;
        for (int k = 0; k < f->loops; k++) open += f->loop[k].open && in_play(f, k);
        snprintf(s, sizeof s, tr("vector.nodes"), on.n, f->nodes);
        Rect row = cut_top(&r, dp(ROW_H));
        if (small_button(ui_id("drop", 0), cut_right(&row, dp(ROW_H)), "trash", tr("vector.node.delete"), on.n > 0)) { drop(l, f); return r.y0 - top; }
        if (small_button(ui_id("ends", 0), cut_right(&row, dp(ROW_H)), open ? "path-close" : "path-open", tr(open ? "vector.close" : "vector.open"), f->loops > 0)) {
            Form *n = form_new(f);
            for (int k = 0; k < n->loops; k++) if (in_play(f, k)) n->loop[k].open = !open;
            put(l, n);
        }
        if (small_button(ui_id("smooth", 0), cut_right(&row, dp(ROW_H)), "node-smooth", tr("vector.smooth"), on.n > 0)) smooth(l, now(l), true);
        if (small_button(ui_id("corner", 0), cut_right(&row, dp(ROW_H)), "node-corner", tr("vector.corner"), on.n > 0)) smooth(l, now(l), false);
        draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
        cut_top(&r, dp(ROW_GAP));
        double x, y;
        f = now(l);
        if (one >= 0 && one < f->nodes && affine_at(l->origin->m, f->node[one].p[NODE_AT][0], f->node[one].p[NODE_AT][1], &x, &y)) {
            Values v = values(&r, 2);
            bool moved = value_next(&v, ui_id("x", 0), "X", &x, -1e6, 1e6, false, " px");
            moved |= value_next(&v, ui_id("y", 0), "Y", &y, -1e6, 1e6, false, " px");
            if (moved && vector_back(l->origin->m, x, y, &x, &y)) { Form *n = form_new(f); form_drag(n, one, NODE_AT, x, y, false); put(l, n); }
        }
        if (origin_shape(l->origin)) vector_options(&r, false);
    }
    section_magnet(&r);
    section_help(&r, "vector.hint.nodes");
    return r.y0 - top;
}

void tool_node_register(void)
{
    tool_add(&(Tool){ .id = "nodes", .family = TOOLS_VECTORS, .name = "tool.nodes", .icon = "node-select", .key = 'A', .cursor = CURSOR_ARROW, .down = down, .move = move, .up = up, .over = over, .leave = leave, .options = options });
}
