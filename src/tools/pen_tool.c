/* The pen: a click is a corner, and dragging pulls the curve out of the node. It ends on its first node, or
   with Enter; from one end of an open drawing it goes on. */
#include "canvas/assist.h"
#include "canvas/snap.h"
#include "canvas/view.h"
#include "doc/edit.h"
#include "doc/shape.h"
#include "doc/transform.h"
#include "i18n/lang.h"
#include "tools/sections.h"
#include "tools/tool.h"
#include "tools/vector.h"

#define KEYBOARD str_hash("pen keyboard")

/* f: all the drawing, with the curve that is being made as the last of its loops. layer: whose it is, or 0. */
static struct { bool on, pulling, closing; Form *f; u32 layer, canvas; double m[9]; bool snapped; double x, y; } pen;

static FormLoop *loop(void) { return &pen.f->loop[pen.f->loops - 1]; }
static FormNode *node(int i) { return &pen.f->node[loop()->first + i]; }

static void stop(void)
{
    form_free(pen.f);
    memset(&pen, 0, sizeof pen);
    if (ui_focus() == KEYBOARD) ui_set_focus(0);
    snap_release();
    ui_dirty_all();
}

bool pen_is_open(void) { return pen.on; }

void pen_end(bool keep)
{
    if (!pen.on) return;
    if (keep && loop()->n > 1) {
        bool open = loop()->open;
        if (pen.layer) edit_do((Edit){ .kind = EDIT_LETTER_PUT, .canvas = pen.canvas, .layer = pen.layer, .form = form_ref(pen.f) });
        else { Origin o = vector_next(open && !vector_next(false).color); vector_put(0, &o, form_ref(pen.f), tr("vector.path"), 0); }
    }
    stop();
}

static void look(bool straight)
{
    const Canvas *c = project_canvas();
    float x = view_back_x(in.x, in.y), y = view_back_y(in.x, in.y);
    if (straight && loop()->n) {        /* from the last node, each 15 degrees */
        double ax, ay, k = project_current()->aspect;
        const double *a = node(loop()->n - 1)->p[NODE_AT];
        if (affine_at(pen.m, a[0], a[1], &ax, &ay)) {
            double dx = (x - ax) * k, dy = y - ay, r = hypot(dx, dy), t = floor(atan2(dy, dx) * 12 / IRO_PI + .5) * IRO_PI / 12;
            x = (float)(ax + cos(t) * r / k);
            y = (float)(ay + sin(t) * r);
        }
        snap_release();
    } else if (assist.snap && c && !pen.pulling) snap_point(c, view_reach(assist.range), &x, &y);
    vector_back(pen.m, x, y, &pen.x, &pen.y);
}

static bool on_node(const Form *f, int i, const double m[9])
{
    double x, y;
    return affine_at(m, f->node[i].p[NODE_AT][0], f->node[i].p[NODE_AT][1], &x, &y) && hypotf(view_x(x, y) - in.x, view_y(x, y) - in.y) < dp(8);
}

/* From one end of what is open in the active layer; that loop goes to the end, and is turned over if it is its beginning. */
static bool go_on(void)
{
    const Layer *l = vector_layer();
    if (!l || layer_still(l)) return false;
    const Form *was = origin_shape(l->origin);
    for (int i = 0; i < was->loops; i++) {
        const FormLoop q = was->loop[i];
        bool head = q.open && on_node(was, q.first, l->origin->m), tail = q.open && on_node(was, q.first + q.n - 1, l->origin->m);
        if (!head && !tail) continue;
        Form *f = form_new(was);
        int to = 0;
        for (int pass = 0, at = 0; pass < 2; pass++) for (int k = 0; k < was->loops; k++) {
            if ((k == i) != pass) continue;
            const FormLoop o = was->loop[k];
            f->loop[at++] = (FormLoop){ to, o.n, o.open };
            for (int n = 0; n < o.n; n++) {
                FormNode v = was->node[o.first + (pass && !tail ? o.n - 1 - n : n)];
                if (pass && !tail) { FormNode t = v; memcpy(v.p[NODE_IN], t.p[NODE_OUT], sizeof t.p[0]); memcpy(v.p[NODE_OUT], t.p[NODE_IN], sizeof t.p[0]); }
                f->node[to++] = v;
            }
        }
        pen.f = f;
        pen.layer = l->id;
        memcpy(pen.m, l->origin->m, sizeof pen.m);
        return true;
    }
    return false;
}

static void down(const ToolEvent *e, void *user)
{
    (void)e; (void)user;
    const Canvas *c = project_canvas();
    if (!c) return;
    ui_set_focus(KEYBOARD);
    if (!pen.on) {
        pen.on = true;
        pen.canvas = c->id;
        if (go_on()) { pen.pulling = true; look(false); return; }
        pen.f = shape_empty();
        pen.f->loop = mem_realloc(pen.f->loop, sizeof *pen.f->loop);
        pen.f->loop[0] = (FormLoop){ 0, 0, true };
        pen.f->loops = 1;
        vector_plane(pen.m);
    }
    int n = loop()->n;
    if (n > 1 && on_node(pen.f, loop()->first, pen.m)) { loop()->open = false; pen.closing = pen.pulling = true; return; }
    if (n && on_node(pen.f, loop()->first + n - 1, pen.m)) {       /* the last one: from there on, a corner; or it is pulled again */
        memcpy(node(n - 1)->p[NODE_OUT], node(n - 1)->p[NODE_AT], sizeof node(0)->p[0]);
        pen.pulling = true;
        return;
    }
    look(in.shift);
    pen.f->node = mem_realloc(pen.f->node, (size_t)(pen.f->nodes + 1) * sizeof *pen.f->node);
    pen.f->node[pen.f->nodes++] = (FormNode){ { { pen.x, pen.y }, { pen.x, pen.y }, { pen.x, pen.y } }, doc_new_id() };
    loop()->n++;
    pen.pulling = true;
}

static void move(const ToolEvent *e, void *user)
{
    (void)e; (void)user;
    if (!pen.on || !pen.pulling) return;
    FormNode *n = node(pen.closing ? 0 : loop()->n - 1);
    double x, y;
    if (!affine_at(pen.m, n->p[NODE_AT][0], n->p[NODE_AT][1], &x, &y) || hypotf(view_x(x, y) - in.x, view_y(x, y) - in.y) < dp(4)) return;
    look(false);
    double dx = pen.x - n->p[NODE_AT][0], dy = pen.y - n->p[NODE_AT][1];
    if (in.shift) { double r = hypot(dx, dy), t = floor(atan2(dy, dx) * 12 / IRO_PI + .5) * IRO_PI / 12; dx = cos(t) * r; dy = sin(t) * r; }
    /* of the one that closes it only what comes to it is pulled; with Alt each side goes by itself */
    if (!pen.closing) { n->p[NODE_OUT][0] = n->p[NODE_AT][0] + dx; n->p[NODE_OUT][1] = n->p[NODE_AT][1] + dy; }
    if (pen.closing || !in.alt) { n->p[NODE_IN][0] = n->p[NODE_AT][0] - dx; n->p[NODE_IN][1] = n->p[NODE_AT][1] - dy; }
}

static void up(const ToolEvent *e, void *user)
{
    (void)e; (void)user;
    pen.pulling = false;
    if (pen.on && pen.closing) pen_end(true);
}

static void back(void)
{
    if (loop()->n) { loop()->n--; pen.f->nodes--; }
    if (!loop()->n) stop();
    ui_dirty_all();
}

static void keys(void)
{
    if (ui_key_hit(VK_RETURN) || ui_key_hit(VK_ESCAPE)) { pen_end(true); return; }
    if (ui_key_hit(VK_BACK) || ui_key_hit(VK_DELETE) || (in.ctrl && ui_key_hit('Z'))) { back(); return; }
    vector_pass_keys();
}

static void over(const ToolEvent *e, bool here, void *user)
{
    (void)e; (void)user;
    const Canvas *c = project_canvas();
    if (pen.on && (!c || c->id != pen.canvas || (pen.layer && canvas_find_layer(c, pen.layer) < 0))) stop();
    if (!pen.on) {
        const Layer *l = vector_layer();
        if (here && c && assist.snap) { float x = view_back_x(in.x, in.y), y = view_back_y(in.x, in.y); snap_point(c, view_reach(assist.range), &x, &y); }
        if (l && !layer_unseen(l)) {    /* the ends from where it can go on */
            const Form *f = origin_shape(l->origin);
            for (int i = 0; i < f->loops; i++) for (int k = 0; k < 2 && f->loop[i].open; k++) {
                const double *at = f->node[f->loop[i].first + (k ? f->loop[i].n - 1 : 0)].p[NODE_AT];
                double x, y;
                if (affine_at(l->origin->m, at[0], at[1], &x, &y)) vector_knob(x, y, 3.5f, false, theme.accent);
            }
        }
        return;
    }
    if (!ui_focus() && !in.down[MOUSE_LEFT]) ui_set_focus(KEYBOARD);
    if (ui_focus() == KEYBOARD) keys();
    if (!pen.on) return;
    int n = loop()->n;
    if (here && !pen.pulling) look(in.shift); else if (!here) snap_release();
    Form *f = form_new(pen.f);
    bool closes = n > 1 && !pen.pulling && on_node(pen.f, loop()->first, pen.m);
    if (here && !pen.pulling) {         /* up to the pointer */
        FormLoop *q = &f->loop[f->loops - 1];
        if (closes) q->open = false;
        else {
            f->node = mem_realloc(f->node, (size_t)(f->nodes + 1) * sizeof *f->node);
            f->node[f->nodes++] = (FormNode){ { { pen.x, pen.y }, { pen.x, pen.y }, { pen.x, pen.y } }, 0 };
            q->n++;
        }
    }
    vector_draw(f, 0, pen.m, theme.accent);
    form_free(f);
    for (int i = 0; i < n; i++) {
        const FormNode *v = node(i);
        double x, y, hx, hy;
        if (!affine_at(pen.m, v->p[NODE_AT][0], v->p[NODE_AT][1], &x, &y)) continue;
        for (int k = 0; k < 3 && i >= n - 1 - (pen.closing ? n : 0); k += 2) {
            if (!memcmp(v->p[k], v->p[NODE_AT], sizeof v->p[0]) || !affine_at(pen.m, v->p[k][0], v->p[k][1], &hx, &hy)) continue;
            draw_line(view_x(x, y), view_y(x, y), view_x(hx, hy), view_y(hx, hy), 1, theme.accent);
            vector_knob(hx, hy, 2.5f, true, theme.accent);
        }
        vector_knob(x, y, !i && closes ? 5 : 3, false, i == n - 1 ? theme.accent : 0xFFFFFFFF);
    }
}

static void leave(void *user) { (void)user; pen_end(true); }

static float options(Rect r, void *user)
{
    (void)user;
    float y = r.y0;
    vector_options(&r, false);
    section_magnet(&r);
    section_help(&r, "vector.hint.pen");
    return r.y0 - y;
}

void tool_pen_register(void)
{
    tool_add(&(Tool){ .id = "pen", .family = TOOLS_VECTORS, .name = "tool.pen", .icon = "pen", .key = 'N', .cursor = CURSOR_CROSS, .down = down, .move = move, .up = up, .over = over, .leave = leave, .options = options });
}
