#include "dock/tree.h"

#define LEAST 32.f              /* dp: no panel gets narrower by dragging */

static Node *new_node(bool leaf)
{
    static u32 next = 1000;
    Node *n = mem_alloc(sizeof *n);
    n->id = next++;
    n->leaf = leaf;
    n->size = 280;
    return n;
}

Node *tree_leaf(const char *panel, float size)
{
    Node *n = new_node(true);
    n->size = size;
    vec_push(&n->tab, mem_strdup(panel));
    return n;
}

static void free_node(Node *n)
{
    if (!n) return;
    for (int i = 0; i < n->kid.n; i++) free_node(n->kid.v[i]);
    for (int i = 0; i < n->tab.n; i++) mem_free(n->tab.v[i]);
    vec_free(&n->kid);
    vec_free(&n->tab);
    mem_free(n);
}

void tree_free(Tree *t)
{
    free_node(t->root);
    for (int i = 0; i < t->floats.n; i++) free_node(t->floats.v[i].leaf);
    vec_free(&t->floats);
    t->root = NULL;
}

static Node *find(Node *n, const char *panel, int *index)
{
    if (!n) return NULL;
    for (int i = 0; i < n->tab.n; i++) if (!strcmp(n->tab.v[i], panel)) { if (index) *index = i; return n; }
    for (int i = 0; i < n->kid.n; i++) {
        Node *f = find(n->kid.v[i], panel, index);
        if (f) return f;
    }
    return NULL;
}

Node *tree_find(const Tree *t, const char *panel, int *index)
{
    Node *n = find(t->root, panel, index);
    for (int i = 0; i < t->floats.n && !n; i++) n = find(t->floats.v[i].leaf, panel, index);
    return n;
}

bool tree_is_float(const Tree *t, const Node *leaf)
{
    for (int i = 0; i < t->floats.n; i++) if (t->floats.v[i].leaf == leaf) return true;
    return false;
}

static int index_of(const Node *n)
{
    for (int i = 0; i < n->parent->kid.n; i++) if (n->parent->kid.v[i] == n) return i;
    return 0;
}

static void replace(Tree *t, Node *old, Node *with)
{
    with->parent = old->parent;
    with->size = old->size;
    if (old->parent) old->parent->kid.v[index_of(old)] = with;
    else t->root = with;
}

/* A row with one child is that child; a row inside a row is the same row. */
static void tidy(Tree *t, Node *n)
{
    while (n) {
        Node *up = n->parent;
        if (n->kid.n == 1) {
            Node *only = n->kid.v[0];
            replace(t, n, only);
            n->kid.n = 0;
            free_node(n);
            n = only;
            if (n->leaf) { n = up; continue; }
        }
        if (up && !n->leaf && n->column == up->column) {
            int at = index_of(n);
            vec_remove(&up->kid, at);
            for (int i = 0; i < n->kid.n; i++) {
                n->kid.v[i]->parent = up;
                vec_insert(&up->kid, at + i, n->kid.v[i]);
            }
            n->kid.n = 0;
            free_node(n);
        }
        n = up;
    }
}

void tree_remove(Tree *t, const char *panel)
{
    int i;
    Node *n = tree_find(t, panel, &i);
    if (!n) return;
    mem_free(n->tab.v[i]);
    vec_remove(&n->tab, i);
    if (n->active > i || n->active >= n->tab.n) n->active = imax(0, n->active - 1);
    if (n->tab.n) return;
    for (int k = 0; k < t->floats.n; k++)
        if (t->floats.v[k].leaf == n) { free_node(n); vec_remove(&t->floats, k); return; }
    Node *up = n->parent;
    if (!up) t->root = NULL;
    else vec_remove(&up->kid, index_of(n));
    free_node(n);
    tidy(t, up);
}

void tree_insert(Tree *t, Node *at, Side side, Node *leaf)
{
    leaf->parent = NULL;
    if (!t->root) { t->root = leaf; return; }
    if (!at) at = t->root;
    bool column = side == SIDE_TOP || side == SIDE_BOTTOM, after = side == SIDE_RIGHT || side == SIDE_BOTTOM;
    Node *row = at->parent;
    if (!at->leaf && at->column == column) {
        leaf->parent = at;
        vec_insert(&at->kid, after ? at->kid.n : 0, leaf);
        return;
    }
    if (!row || row->column != column) {
        row = new_node(false);
        row->column = column;
        replace(t, at, row);
        at->parent = row;
        vec_push(&row->kid, at);
    }
    leaf->parent = row;
    vec_insert(&row->kid, index_of(at) + (after ? 1 : 0), leaf);
}

void tree_add_tab(Node *leaf, const char *panel, int index)
{
    index = index < 0 ? leaf->tab.n : iclamp(index, 0, leaf->tab.n);
    vec_insert(&leaf->tab, index, mem_strdup(panel));
    leaf->active = index;
}

static bool flexible(const Node *n)
{
    for (int i = 0; i < n->tab.n; i++) if (!strcmp(n->tab.v[i], "canvas")) return true;
    for (int i = 0; i < n->kid.n; i++) if (flexible(n->kid.v[i])) return true;
    return false;
}

static void place(Node *n, Rect r, float gap, float scale)
{
    n->r = r;
    if (n->leaf || !n->kid.n) return;
    float room = (n->column ? rect_h(r) : rect_w(r)) - gap * (float)(n->kid.n - 1), fixed = 0, flex = 0;
    int nflex = 0;
    for (int i = 0; i < n->kid.n; i++) {
        if (flexible(n->kid.v[i])) { nflex++; flex += n->kid.v[i]->size; }
        else fixed += n->kid.v[i]->size * scale;
    }
    /* nobody to take the rest: all of them share it; no room: all of them give */
    float least = (float)nflex * LEAST * scale;
    float k = !nflex || fixed > room - least ? fmax2(0, room - least) / fmax2(1, fixed) : 1;
    float left = fmax2(0, room - fixed * k), at = n->column ? r.y0 : r.x0;
    for (int i = 0; i < n->kid.n; i++) {
        Node *c = n->kid.v[i];
        float s = flexible(c) ? left * c->size / fmax2(1, flex) : c->size * scale * k;
        float a = floorf(at + .5f), b = i == n->kid.n - 1 ? (n->column ? r.y1 : r.x1) : floorf(at + s + .5f);
        place(c, n->column ? (Rect){ r.x0, a, r.x1, b } : (Rect){ a, r.y0, b, r.y1 }, gap, scale);
        at += s + gap;
    }
}

void tree_layout(Tree *t, Rect area, float gap, float scale)
{
    if (t->root) place(t->root, area, gap, scale);
    for (int i = 0; i < t->floats.n; i++) {
        Float *f = &t->floats.v[i];
        float w = fmin2(rect_w(f->r) * scale, rect_w(area)), h = fmin2(rect_h(f->r) * scale, rect_h(area));
        float x = fclamp(area.x0 + f->r.x0 * scale, area.x0, area.x1 - w), y = fclamp(area.y0 + f->r.y0 * scale, area.y0, area.y1 - h);
        f->leaf->r = rect_round(rect(x, y, w, h));
    }
}

void tree_resize(Node *n, int i, float delta, float scale)
{
    if (i < 0 || i + 1 >= n->kid.n) return;
    for (int k = 0; k < n->kid.n; k++) {
        Rect r = n->kid.v[k]->r;
        n->kid.v[k]->size = (n->column ? rect_h(r) : rect_w(r)) / scale;
    }
    Node *a = n->kid.v[i], *b = n->kid.v[i + 1];
    float sum = a->size + b->size, least = fmin2(LEAST, sum / 2);
    a->size = fclamp(a->size + delta / scale, least, sum - least);
    b->size = sum - a->size;
}

/* ---- keeping it ---- */

static void save(const Node *n, JsonOut *w, const char *key)
{
    jw_begin(w, key, '{');
    jw_num(w, "size", n->size);
    if (n->leaf) {
        jw_num(w, "active", n->active);
        jw_begin(w, "tabs", '[');
        for (int i = 0; i < n->tab.n; i++) jw_str(w, NULL, n->tab.v[i]);
        jw_end(w, ']');
    } else {
        jw_begin(w, n->column ? "column" : "row", '[');
        for (int i = 0; i < n->kid.n; i++) save(n->kid.v[i], w, NULL);
        jw_end(w, ']');
    }
    jw_end(w, '}');
}

void tree_save(const Tree *t, JsonOut *w, const char *key)
{
    jw_begin(w, key, '{');
    if (t->root) save(t->root, w, "root");
    jw_begin(w, "floats", '[');
    for (int i = 0; i < t->floats.n; i++) {
        Rect r = t->floats.v[i].r;
        jw_begin(w, NULL, '{');
        jw_num(w, "x", r.x0);
        jw_num(w, "y", r.y0);
        jw_num(w, "w", rect_w(r));
        jw_num(w, "h", rect_h(r));
        save(t->floats.v[i].leaf, w, "group");
        jw_end(w, '}');
    }
    jw_end(w, ']');
    jw_end(w, '}');
}

typedef VEC(const char *) Seen;

/* A panel appears once, whatever the file says. */
static Node *load(const Json *j, Seen *seen, int depth)
{
    const Json *tabs = json_get(j, "tabs"), *kids = json_get(j, "row");
    bool column = !kids;
    if (!kids) kids = json_get(j, "column");
    if (depth > 24 || (!tabs && !kids)) return NULL;
    Node *n = new_node(tabs != NULL);
    n->column = column;
    n->size = fclamp((float)json_num(j, "size", 280), 36, 8000);
    if (tabs) {
        json_each(s, tabs) {
            bool twice = s->type != JSON_STR || !*s->str;
            for (int i = 0; i < seen->n && !twice; i++) twice = !strcmp(seen->v[i], s->str);
            if (twice) continue;
            vec_push(seen, s->str);
            vec_push(&n->tab, mem_strdup(s->str));
        }
        n->active = iclamp((int)json_num(j, "active", 0), 0, imax(0, n->tab.n - 1));
    } else json_each(k, kids) {
        Node *c = load(k, seen, depth + 1);
        if (!c) continue;
        c->parent = n;
        vec_push(&n->kid, c);
    }
    if (n->tab.n || n->kid.n > 1) return n;
    Node *only = n->kid.n ? n->kid.v[0] : NULL;
    if (only) { only->parent = NULL; only->size = n->size; }
    n->kid.n = 0;
    free_node(n);
    return only;
}

bool tree_load(Tree *t, const Json *j)
{
    Seen seen = { 0 };
    if (!j) return false;
    tree_free(t);
    t->root = load(json_get(j, "root"), &seen, 0);
    json_each(f, json_get(j, "floats")) {
        Node *n = load(json_get(f, "group"), &seen, 0);
        if (n && !n->leaf) { free_node(n); n = NULL; }
        if (!n) continue;
        Float fl = { n, rect((float)json_num(f, "x", 80), (float)json_num(f, "y", 80),
                             fclamp((float)json_num(f, "w", 280), 120, 8000), fclamp((float)json_num(f, "h", 360), 80, 8000)) };
        vec_push(&t->floats, fl);
    }
    vec_free(&seen);
    return true;
}
