/* What can be asked of the workspace, and keeping it. */
#include "core/str.h"
#include "dock/dock_internal.h"
#include "panels/panel.h"
#include "ui/ui.h"

Tree dock_tree;
static VEC(DockOp) ops;
static VEC(char *) shown;       /* the panels that were in view at the last layout */

static u32 resting;             /* the view that shows the only one, or 0 */
static char alone[64];

const char *dock_alone(void) { return resting ? alone : ""; }
void dock_set_alone(const char *p) { str_copy(alone, sizeof alone, p); ui_dirty_all(); }

void dock_rest(u32 view)
{
    resting = view;
    if (alone[0] && !panel_find(alone)) alone[0] = 0;
    dock_tell_visible();
}

void dock_work(void) { resting = 0; alone[0] = 0; }

static bool stands_alone(const char *p)
{
    const Panel *x = resting ? panel_find(p) : NULL;
    return x && !x->works;
}

void dock_queue(DockOp op) { vec_push(&ops, op); ui_dirty_all(); }

static DockOp op_for(DockOpKind kind, const char *panel)
{
    DockOp o = { .kind = kind };
    str_copy(o.panel, sizeof o.panel, panel);
    return o;
}

void dock_open(const char *p) { if (stands_alone(p)) dock_set_alone(p); else dock_queue(op_for(OP_OPEN, p)); }
void dock_close(const char *p) { if (resting) { if (!strcmp(alone, p)) dock_set_alone(""); } else dock_queue(op_for(OP_CLOSE, p)); }
void dock_float(const char *p) { dock_queue(op_for(OP_FLOAT, p)); }
void dock_toggle(const char *p) { if (dock_is_open(p)) dock_close(p); else dock_open(p); }
void dock_default(void) { dock_queue((DockOp){ .kind = OP_DEFAULT }); }
void dock_forget_unknown(void) { dock_queue((DockOp){ .kind = OP_FORGET }); }

bool dock_is_open(const char *p) { return resting ? !strcmp(alone, p) : tree_find(&dock_tree, p, NULL) != NULL; }
bool dock_empty(void) { return !dock_tree.root && !dock_tree.floats.n; }

bool dock_is_floating(const char *p)
{
    Node *n = tree_find(&dock_tree, p, NULL);
    return n && tree_is_float(&dock_tree, n);
}

bool dock_is_visible(const char *p)
{
    if (resting) return !strcmp(alone, p);
    int i;
    Node *n = tree_find(&dock_tree, p, &i);
    return n && n->active == i;
}

void dock_dirty(const char *p)
{
    if (resting) { if (!strcmp(alone, p)) ui_dirty(resting); return; }
    int i;
    Node *n = tree_find(&dock_tree, p, &i);
    if (n && n->active == i) ui_dirty(n->id);
}

/* ---- where a panel goes ---- */

static PanelHome home_of(const Node *n)
{
    while (!n->leaf) n = n->kid.v[0];
    const Panel *p = n->tab.n ? panel_find(n->tab.v[0]) : NULL;
    return p ? p->home : HOME_CENTER;
}

/* The last group whose first panel lives at that side. */
static Node *neighbour(Node *n, PanelHome home)
{
    if (!n) return NULL;
    if (n->leaf) return home_of(n) == home ? n : NULL;
    for (int i = n->kid.n - 1; i >= 0; i--) {
        Node *f = neighbour(n->kid.v[i], home);
        if (f) return f;
    }
    return NULL;
}

static void dock_home(const char *id)
{
    const Panel *p = panel_find(id);
    PanelHome home = p ? p->home : HOME_RIGHT;
    float size = p && p->size > 0 ? p->size : 280;
    Node *near_ = neighbour(dock_tree.root, home);
    /* side panels share their column, as long as each keeps a useful height */
    bool room = near_ && !(rect_h(near_->r) > 0 && rect_h(near_->r) < dp(300));
    if (near_ && home == HOME_RIGHT && room) {
        tree_insert(&dock_tree, near_, SIDE_BOTTOM, tree_leaf(id, 300));
        near_->size = 300;              /* after: until now it may have been a width */
        return;
    }
    if (near_) { tree_add_tab(near_, id, -1); return; }
    Node *leaf = tree_leaf(id, size);
    if (home == HOME_LEFT) tree_insert(&dock_tree, NULL, SIDE_LEFT, leaf);
    else if (home == HOME_RIGHT) tree_insert(&dock_tree, NULL, SIDE_RIGHT, leaf);
    else if (home == HOME_BOTTOM) tree_insert(&dock_tree, neighbour(dock_tree.root, HOME_CENTER), SIDE_BOTTOM, leaf);
    else if (home == HOME_BESIDE) {
        Node *c = neighbour(dock_tree.root, HOME_CENTER);
        while (c && c->parent && c->parent->column) c = c->parent;
        tree_insert(&dock_tree, c, SIDE_LEFT, leaf);
    } else {
        Node *l = neighbour(dock_tree.root, HOME_LEFT), *r = neighbour(dock_tree.root, HOME_RIGHT);
        if (l) {
            while (l->parent && l->parent->column) l = l->parent;
            tree_insert(&dock_tree, l, SIDE_RIGHT, leaf);
        } else if (r) {
            while (r->parent && r->parent->column) r = r->parent;
            tree_insert(&dock_tree, r, SIDE_LEFT, leaf);
        } else tree_insert(&dock_tree, NULL, SIDE_TOP, leaf);
    }
}

/* A group on its way to another place: its panels, in order, and the one in front. */
typedef struct { char v[32][64]; int n, active; } Group;

static Group group_of(const Node *n, const char *panel, bool whole)
{
    Group g = { 0 };
    if (!whole || !n) { str_copy(g.v[0], sizeof g.v[0], panel); g.n = 1; return g; }
    for (int i = 0; i < n->tab.n && g.n < COUNT(g.v); i++) str_copy(g.v[g.n++], sizeof g.v[0], n->tab.v[i]);
    g.active = imin(n->active, g.n - 1);
    return g;
}

/* The ones that go with the first, which is already in that leaf. */
static void join(Node *leaf, const Group *g)
{
    for (int i = 1; i < g->n; i++) { tree_remove(&dock_tree, g->v[i]); tree_add_tab(leaf, g->v[i], -1); }
    leaf->active = g->active;
}

static void make_float(const char *id, float x, float y)
{
    const Panel *p = panel_find(id);
    Node *n = tree_find(&dock_tree, id, NULL);
    float w = n && !rect_empty(n->r) ? rect_w(n->r) / ui_scale() : 300, h = n && !rect_empty(n->r) ? rect_h(n->r) / ui_scale() : 360;
    if (p && p->home == HOME_CENTER) { w = 640; h = 460; }
    tree_remove(&dock_tree, id);
    Float f = { tree_leaf(id, 300), rect(x, y, fclamp(w, 220, 640), fclamp(h, 160, 520)) };
    vec_push(&dock_tree.floats, f);
}

static void forget_unknown(void)
{
    for (bool again = true; again;) {
        again = false;
        char gone[64] = "";
        Node *stack[256];
        int n = 0;
        if (dock_tree.root) stack[n++] = dock_tree.root;
        for (int i = 0; i < dock_tree.floats.n && n < 256; i++) stack[n++] = dock_tree.floats.v[i].leaf;
        while (n && !again) {
            Node *x = stack[--n];
            for (int i = 0; i < x->kid.n && n < 256; i++) stack[n++] = x->kid.v[i];
            for (int i = 0; i < x->tab.n && !again; i++)
                if (!panel_find(x->tab.v[i])) { str_copy(gone, sizeof gone, x->tab.v[i]); again = true; }
        }
        if (again) tree_remove(&dock_tree, gone);
    }
}

static void apply(const DockOp *o)
{
    int i;
    Node *n = tree_find(&dock_tree, o->panel, &i);
    switch (o->kind) {
    case OP_OPEN:
        if (n) n->active = i; else dock_home(o->panel);
        break;
    case OP_CLOSE: tree_remove(&dock_tree, o->panel); break;
    case OP_FLOAT:
        if (n && tree_is_float(&dock_tree, n)) { tree_remove(&dock_tree, o->panel); dock_home(o->panel); }
        else if (n) make_float(o->panel, 120, 90);
        break;
    case OP_ACTIVATE: if (n) n->active = i; break;
    case OP_DEFAULT: {
        static const struct { const char *id; float size; } all[] = { { "canvas", 0 }, { "tools", 0 }, { "color", 262 }, { "tool-options", 290 }, { "layers", 250 } };
        tree_free(&dock_tree);
        for (int k = 0; k < COUNT(all); k++) dock_home(all[k].id);
        for (int k = 2; k < COUNT(all); k++) if ((n = tree_find(&dock_tree, all[k].id, NULL)) != NULL) n->size = all[k].size;
        if (n) {                /* together with the layers, which stay in front */
            tree_add_tab(n, "canvases", -1);
            tree_add_tab(n, "guides", -1);

            tree_add_tab(n, "formulas", -1);
            n->active = 0;
        }
        break;
    }
    case OP_FORGET: forget_unknown(); break;
    case OP_RAISE:
        for (int k = 0; k < dock_tree.floats.n - 1; k++)
            if (dock_tree.floats.v[k].leaf->id == o->target) {
                Float f = dock_tree.floats.v[k];
                vec_remove(&dock_tree.floats, k);
                vec_push(&dock_tree.floats, f);
                ui_redraw_all();
                break;
            }
        break;
    case OP_DROP_FLOAT: {
        Group g = group_of(n, o->panel, o->whole);
        make_float(g.v[0], o->x, o->y);
        join(dock_tree.floats.v[dock_tree.floats.n - 1].leaf, &g);
        break;
    }
    case OP_DROP: {
        Node *to = dock_node(o->target);
        if (!to && o->target) break;
        if (to && to == n && (o->whole || n->tab.n == 1)) break;        /* onto itself */
        Group g = group_of(n, o->panel, o->whole);
        if (to && o->side == SIDE_CENTER && o->whole) {
            int at = o->index < 0 ? to->tab.n : iclamp(o->index, 0, to->tab.n);
            for (int k = 0; k < g.n; k++) { tree_remove(&dock_tree, g.v[k]); tree_add_tab(to, g.v[k], at + k); }
            to->active = at + g.active;
            break;
        }
        if (to && o->side == SIDE_CENTER) {
            int at = o->index;
            if (to == n && at > i) at--;
            tree_remove(&dock_tree, o->panel);
            tree_add_tab(to, o->panel, at);
            break;
        }
        const Panel *p = panel_find(o->panel);
        float rest = 0;
        bool column = o->side == SIDE_TOP || o->side == SIDE_BOTTOM;
        float size = p && !to && dock_tree.root ? (column ? 240 : p->size > 0 ? p->size : 280) : 280;
        if (p && p->bar) size = p->size;         /* as thick at any side: when it is this low its tab goes beside it */
        if (to && p && p->bar) {
            rest = fmax2(size, (column ? rect_h(to->r) : rect_w(to->r)) / ui_scale() - size);
            if (to->parent && to->parent->column == column) to->size = rest;
        } else if (to) {
            /* half for each */
            rest = (column ? rect_h(to->r) : rect_w(to->r)) / ui_scale();
            size = rest / 2;
            /* but one that comes from a side keeps its width */
            if (!column && n && home_of(n) != HOME_CENTER && home_of(to) == HOME_CENTER && rect_w(n->r) > 0) size = fmin2(size, fmax2(200, rect_w(n->r) / ui_scale()));
            rest -= size;
            if (to->parent && to->parent->column == column) to->size = rest;
        }
        Node *leaf = tree_leaf(g.v[0], size);
        /* the target must outlive the removal: it does, since it has other tabs or is another group */
        for (int k = 0; k < g.n; k++) tree_remove(&dock_tree, g.v[k]);
        for (int k = 1; k < g.n; k++) tree_add_tab(leaf, g.v[k], -1);
        leaf->active = g.active;
        tree_insert(&dock_tree, to, o->side, leaf);
        if (to && to->parent == leaf->parent) { to->size = rest; leaf->size = size; }
        break;
    }
    }
}

static Node *node_in(Node *n, u32 id)
{
    if (!n || n->id == id) return n;
    for (int i = 0; i < n->kid.n; i++) {
        Node *f = node_in(n->kid.v[i], id);
        if (f) return f;
    }
    return NULL;
}

Node *dock_node(u32 id)
{
    if (!id) return NULL;
    Node *n = node_in(dock_tree.root, id);
    for (int i = 0; i < dock_tree.floats.n && !n; i++) n = node_in(dock_tree.floats.v[i].leaf, id);
    return n;
}

void dock_apply(void)
{
    for (int i = 0; i < ops.n; i++) { DockOp o = ops.v[i]; apply(&o); }
    ops.n = 0;
}

/* ---- telling panels whether anybody sees them ---- */

typedef VEC(char *) Names;

static void collect(const Node *n, Names *list)
{
    if (!n) return;
    if (n->tab.n) vec_push(list, mem_strdup(n->tab.v[n->active]));
    for (int i = 0; i < n->kid.n; i++) collect(n->kid.v[i], list);
}

void dock_tell_visible(void)
{
    Names now = { 0 };
    if (resting) { if (alone[0]) vec_push(&now, mem_strdup(alone)); }
    else {
        collect(dock_tree.root, &now);
        for (int i = 0; i < dock_tree.floats.n; i++) collect(dock_tree.floats.v[i].leaf, &now);
    }
    for (int turn = 0; turn < 2; turn++) {
        int an = turn ? now.n : shown.n, bn = turn ? shown.n : now.n;
        char **a = turn ? now.v : shown.v, **b = turn ? shown.v : now.v;
        for (int i = 0; i < an; i++) {
            bool both = false;
            for (int k = 0; k < bn; k++) both |= !strcmp(a[i], b[k]);
            const Panel *p = both ? NULL : panel_find(a[i]);
            if (p && p->visible) p->visible(turn == 1);
        }
    }
    for (int i = 0; i < shown.n; i++) mem_free(shown.v[i]);
    vec_free(&shown);
    shown.v = now.v;
    shown.n = now.n;
    shown.cap = now.cap;
}

void dock_save(JsonOut *w, const char *key) { dock_apply(); tree_save(&dock_tree, w, key); }
/* Until 0.21 the bar of tools was 38 thick; one kept from then, and never changed, is as thick as those of now. */
static void slim(Node *n)
{
    const Panel *p = n->leaf && n->tab.n == 1 ? panel_find(n->tab.v[0]) : NULL;
    if (p && p->bar && fabsf(n->size - 38) < 1) n->size = p->size;
    for (int i = 0; i < n->kid.n; i++) slim(n->kid.v[i]);
}

void dock_load(const Json *j)
{
    if (!tree_load(&dock_tree, j)) return;
    if (dock_tree.root) slim(dock_tree.root);
    ui_dirty_all();
}
