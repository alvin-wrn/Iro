#include "script/syntax.h"

Value v_text(Arena *a, const char *s)
{
    size_t n = strlen(s) + 1;
    char *t = arena_alloc(a, n);
    memcpy(t, s, n);
    return (Value){ .kind = V_TEXT, .as.s = t };
}

Value v_list(Arena *a)
{
    ValueList *l = arena_alloc(a, sizeof *l);
    *l = (ValueList){ 0, 0, NULL, a };
    return (Value){ .kind = V_LIST, .as.list = l };
}

void v_push(Value *list, Value v)
{
    ValueList *l = list->as.list;
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 8;
        Value *more = arena_alloc(l->arena, (size_t)cap * sizeof *more);
        if (l->n) memcpy(more, l->v, (size_t)l->n * sizeof *more);
        l->v = more;
        l->cap = cap;
    }
    l->v[l->n++] = v;
}

static bool same(const Value *a, const Value *b, int deep)
{
    if (a->kind != b->kind) return false;
    switch (a->kind) {
    case V_NONE: return true;
    case V_BOOL: return a->as.on == b->as.on;
    case V_NUMBER: return a->as.n == b->as.n;
    case V_TEXT: return !strcmp(a->as.s, b->as.s);
    case V_COLOR: return a->as.color == b->as.color;
    case V_RANGE: return a->as.range.from == b->as.range.from && a->as.range.to == b->as.range.to && a->as.range.by == b->as.range.by;
    case V_THING: return a->as.thing.kind == b->as.thing.kind && a->as.thing.id == b->as.thing.id && a->as.thing.sub == b->as.thing.sub;
    case V_FUNCTION: return !strcmp(a->as.name, b->as.name);
    case V_LIST:
        if (a->as.list == b->as.list) return true;
        if (a->as.list->n != b->as.list->n || deep > 50) return false;
        for (int i = 0; i < a->as.list->n; i++) if (!same(&a->as.list->v[i], &b->as.list->v[i], deep + 1)) return false;
        return true;
    }
    return false;
}

bool v_same(const Value *a, const Value *b) { return same(a, b, 0); }

bool v_true(const Value *v)
{
    switch (v->kind) {
    case V_NONE: return false;
    case V_BOOL: return v->as.on;
    case V_NUMBER: return v->as.n != 0;
    case V_TEXT: return v->as.s[0] != 0;
    default: return true;
    }
}

static Value copy(Arena *a, Value v, int deep);

static Expr *copy_node(Arena *a, const Expr *n, int deep)
{
    if (!n) return NULL;
    Expr *c = arena_alloc(a, sizeof *c);
    *c = *n;
    c->v = copy(a, n->v, deep);
    if (n->s) c->s = v_text(a, n->s).as.s;
    c->a = copy_node(a, n->a, deep);
    c->b = copy_node(a, n->b, deep);
    c->c = copy_node(a, n->c, deep);
    c->kid = n->kids ? arena_alloc(a, (size_t)n->kids * sizeof *c->kid) : NULL;
    for (int i = 0; i < n->kids; i++) c->kid[i] = copy_node(a, n->kid[i], deep);
    return c;
}

static Value copy(Arena *a, Value v, int deep)
{
    if (v.live) v.live = copy_node(a, v.live, deep);
    if (v.kind == V_TEXT || v.kind == V_FUNCTION) { const char *t = v_text(a, v.kind == V_TEXT ? v.as.s : v.as.name).as.s; if (v.kind == V_TEXT) v.as.s = t; else v.as.name = t; }
    if (v.kind != V_LIST) return v;
    Value n = v_list(a);
    n.live = v.live;
    /* one that is inside itself is not followed for ever */
    for (int i = 0; deep < 50 && i < v.as.list->n; i++) v_push(&n, copy(a, v.as.list->v[i], deep + 1));
    return n;
}

Value v_copy(Arena *a, Value v) { return copy(a, v, 0); }

double range_count(const Value *r)
{
    double by = r->as.range.by, n = floor((r->as.range.to - r->as.range.from) / by + 1e-9) + 1;
    return n > 0 ? n : 0;
}

double range_at(const Value *r, double i) { return r->as.range.from + i * r->as.range.by; }
