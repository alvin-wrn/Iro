#include "doc/document.h"
#include "core/idmap.h"
#include "core/str.h"

int nest_find(const Canvas *c, u32 id)
{
    for (int i = 0; id && i < c->tree.n; i++) if (c->tree.v[i].id == id) return i;
    return -1;
}

int canvas_find_group(const Canvas *c, u32 id)
{
    for (int i = 0; id && i < c->group.n; i++) if (c->group.v[i].id == id) return i;
    return -1;
}

int nest_end(const Canvas *c, int i)
{
    int e = i + 1;
    while (e < c->tree.n && c->tree.v[e].depth > c->tree.v[i].depth) e++;
    return e;
}

/* Where each thing is in its own array, whatever it is. */
static void things(const Canvas *c, IdMap *m)
{
    idmap_make(m, c->layer.n + c->guide.n + c->group.n);
    for (int i = 0; i < c->layer.n; i++) idmap_put(m, c->layer.v[i].id, i);
    for (int i = 0; i < c->guide.n; i++) idmap_put(m, c->guide.v[i].id, i);
    for (int i = 0; i < c->group.n; i++) idmap_put(m, c->group.v[i].id, i);
}

static void places(const Canvas *c, IdMap *m)
{
    idmap_make(m, c->tree.n);
    for (int i = 0; i < c->tree.n; i++) idmap_put(m, c->tree.v[i].id, i);
}

/* Without those that are gone: what was in them is now in what they were in. */
static void forget(Canvas *c, const IdMap *thing)
{
    IdMap at;
    int n = 0;
    places(c, &at);
    for (int i = 0; i < c->tree.n; i++) {
        Nested *t = &c->tree.v[i];
        if (idmap_get(&at, t->id) != i) t->id = 0;              /* twice: the last one */
    }
    for (int i = 0; i < c->tree.n; i++) {
        Nested *t = &c->tree.v[i];
        for (int turns = 0; t->up && idmap_get(thing, t->up) < 0; turns++) {
            int up = idmap_get(&at, t->up);
            t->up = up < 0 || turns > c->tree.n ? 0 : c->tree.v[up].up;
        }
    }
    for (int i = 0; i < c->tree.n; i++) if (idmap_get(thing, c->tree.v[i].id) >= 0) c->tree.v[n++] = c->tree.v[i];
    c->tree.n = n;
    idmap_free(&at);
}

/* A new layer goes beside the one it is over; new guides and groups, on top. */
static void add_new(Canvas *c)
{
    IdMap at;
    places(c, &at);
    bool some = false;
    int more = 0;
    for (int i = 0; i < c->layer.n; i++) some |= idmap_get(&at, c->layer.v[i].id) >= 0;
    if (!some) for (int i = c->layer.n - 1; i >= 0; i--) vec_push(&c->tree, ((Nested){ .kind = NEST_LAYER, .id = c->layer.v[i].id }));
    for (int i = 0; some && i < c->layer.n; i++) {
        u32 id = c->layer.v[i].id;
        if (idmap_get(&at, id) >= 0) continue;
        int by = i ? nest_find(c, c->layer.v[i - 1].id) : -1, to = by;
        for (int k = i + 1; k < c->layer.n && by < 0; k++) if ((by = nest_find(c, c->layer.v[k].id)) >= 0) to = by + 1;
        Nested n = { .kind = NEST_LAYER, .id = id, .up = c->tree.v[by].up };
        vec_insert(&c->tree, to, n);
    }
    for (int i = 0; i < c->group.n; i++) more += idmap_get(&at, c->group.v[i].id) < 0;
    for (int i = 0; i < c->guide.n; i++) more += idmap_get(&at, c->guide.v[i].id) < 0;
    if (more) {
        vec_reserve(&c->tree, c->tree.n + more);
        memmove(c->tree.v + more, c->tree.v, (size_t)c->tree.n * sizeof *c->tree.v);
        c->tree.n += more;
        for (int i = 0; i < c->group.n; i++) if (idmap_get(&at, c->group.v[i].id) < 0) c->tree.v[--more] = (Nested){ .kind = NEST_GROUP, .id = c->group.v[i].id };
        for (int i = 0; i < c->guide.n; i++) if (idmap_get(&at, c->guide.v[i].id) < 0) c->tree.v[--more] = (Nested){ .kind = NEST_GUIDE, .id = c->guide.v[i].id };
    }
    idmap_free(&at);
}

/* Each one after what it is in, those of the same place in the order they already had. */
static void in_order(Canvas *c)
{
    IdMap at;
    int n = c->tree.n, out = 0, *first = mem_alloc((size_t)(n + 1) * 3 * sizeof *first), *next = first + n + 1, *stack = next + n + 1, top = 0;
    Nested *was = c->tree.v, *now = mem_alloc((size_t)(n + 1) * sizeof *now);
    places(c, &at);
    for (int i = 0; i <= n; i++) first[i] = next[i] = -1;
    for (int i = n - 1; i >= 0; i--) {
        int up = idmap_get(&at, was[i].up);
        if (up < 0) { was[i].up = 0; up = n; }
        next[i] = first[up];
        first[up] = i;
    }
    if (first[n] >= 0) stack[top++] = first[n];
    while (top) {
        int i = stack[top - 1];
        if (next[i] >= 0) stack[top - 1] = next[i]; else top--;
        now[out++] = was[i];
        was[i].id = 0;
        if (first[i] >= 0) stack[top++] = first[i];
    }
    /* in a circle: nothing does that, but nothing may be lost either */
    for (int i = 0; i < n; i++) if (was[i].id) { now[out] = was[i]; now[out++].up = 0; }
    idmap_free(&at);
    mem_free(first);
    mem_free(c->tree.v);
    c->tree.v = now;
    c->tree.cap = n + 1;
    /* what each one is in is before it */
    places(c, &at);
    for (int i = 0; i < n; i++) { int up = idmap_get(&at, now[i].up); now[i].depth = up < 0 || up >= i ? 0 : now[up].depth + 1; }
    idmap_free(&at);
}

/* Layers as they are in the list, from the bottom up. */
static void order_layers(Canvas *c, const IdMap *thing)
{
    u32 active = c->layer.n ? c->layer.v[iclamp(c->active, 0, c->layer.n - 1)].id : 0;
    bool same = true;
    int at = c->layer.n;
    Layer *v = NULL;
    for (int pass = 0; pass < 2 && (!pass || !same); pass++) {
        if (pass) v = mem_alloc((size_t)c->layer.n * sizeof *v);
        at = c->layer.n;
        for (int i = 0; i < c->tree.n; i++) {
            if (c->tree.v[i].kind != NEST_LAYER) continue;
            int from = idmap_get(thing, c->tree.v[i].id);
            at--;
            if (pass) v[at] = c->layer.v[from]; else same &= from == at;
        }
    }
    if (same) return;
    memcpy(c->layer.v, v, (size_t)c->layer.n * sizeof *v);
    mem_free(v);
    c->active = canvas_find_layer(c, active);
}

/* What a group hides or locks. */
static void shade(Canvas *c)
{
    IdMap thing, at;
    u8 *how = mem_alloc((size_t)c->tree.n + 1);
    things(c, &thing);
    places(c, &at);
    for (int i = 0; i < c->tree.n; i++) {
        const Nested *t = &c->tree.v[i];
        int k = idmap_get(&thing, t->id), up = idmap_get(&at, t->up);
        u8 h = up < 0 ? 0 : how[up];
        if (t->kind == NEST_LAYER) { c->layer.v[k].veiled = h & 1; c->layer.v[k].barred = h >> 1 & 1; }
        if (t->kind == NEST_GUIDE) { c->guide.v[k].veiled = h & 1; c->guide.v[k].barred = h >> 1 & 1; }
        if (t->kind == NEST_GROUP) h |= (u8)(c->group.v[k].hidden | c->group.v[k].locked << 1);
        how[i] = h;
    }
    idmap_free(&at);
    idmap_free(&thing);
    mem_free(how);
}

void nest_arrange(Canvas *c)
{
    IdMap thing, at;
    things(c, &thing);
    forget(c, &thing);
    add_new(c);
    places(c, &at);
    /* a guide is in the layer it goes with, and in no other */
    for (int i = 0; i < c->guide.n; i++) {
        const Guide *g = &c->guide.v[i];
        Nested *t = &c->tree.v[idmap_get(&at, g->id)];
        int up = idmap_get(&at, t->up);
        if (g->layer && idmap_get(&at, g->layer) >= 0) t->up = g->layer;
        else if (up >= 0 && c->tree.v[up].kind == NEST_LAYER) t->up = c->tree.v[up].up;
    }
    idmap_free(&at);
    in_order(c);
    order_layers(c, &thing);
    idmap_free(&thing);
    shade(c);
}

bool nest_move(Canvas *c, const u32 *id, int n, u32 up, u32 before)
{
    IdMap mine, at;
    int u = nest_find(c, up), b = nest_find(c, before), moved = 0, rest = 0;
    if (n < 1 || (up && u < 0) || (before && (b < 0 || c->tree.v[b].up != up))) return false;
    places(c, &at);
    idmap_make(&mine, n);
    for (int i = 0; i < n; i++) idmap_put(&mine, id[i], i);
    bool ok = true;
    for (int i = 0; i < n && ok; i++) {
        int k = idmap_get(&at, id[i]);
        ok = k >= 0 && (u < 0 || (c->tree.v[u].kind == NEST_LAYER ? c->tree.v[k].kind == NEST_GUIDE : c->tree.v[u].kind == NEST_GROUP));
    }
    for (int i = u, turns = 0; ok && i >= 0 && turns <= c->tree.n; i = idmap_get(&at, c->tree.v[i].up), turns++) ok = idmap_get(&mine, c->tree.v[i].id) < 0;
    /* over one that also goes: over the next that does not */
    while (b >= 0 && idmap_get(&mine, c->tree.v[b].id) >= 0) {
        int e = nest_end(c, b);
        b = e < c->tree.n && c->tree.v[e].up == up ? e : -1;
    }
    if (ok) {
        Nested *part = mem_alloc((size_t)c->tree.n * 2 * sizeof *part), *others = part + c->tree.n;
        int to = -1;
        for (int i = 0; i < c->tree.n; i++) {
            Nested t = c->tree.v[i];
            bool goes = idmap_get(&mine, t.id) >= 0;
            /* what is in one that goes, goes with it already */
            for (int k = idmap_get(&at, t.up), turns = 0; goes && k >= 0 && turns <= c->tree.n; k = idmap_get(&at, c->tree.v[k].up), turns++) if (idmap_get(&mine, c->tree.v[k].id) >= 0) goes = false;
            if (i == b) to = rest;
            if (!goes) { others[rest++] = t; continue; }
            t.up = up;
            part[moved++] = t;
        }
        if (to < 0) to = rest;
        memcpy(c->tree.v, others, (size_t)to * sizeof *part);
        memcpy(c->tree.v + to, part, (size_t)moved * sizeof *part);
        memcpy(c->tree.v + to + moved, others + to, (size_t)(rest - to) * sizeof *part);
        for (int i = 0; i < moved; i++) if (part[i].kind == NEST_GUIDE) c->guide.v[canvas_find_guide(c, part[i].id)].layer = u >= 0 && up && canvas_find_layer(c, up) >= 0 ? up : 0;
        mem_free(part);
    }
    idmap_free(&mine);
    idmap_free(&at);
    return ok;
}

bool nest_beside(Canvas *c, u32 id, u32 other, bool over)
{
    int o = nest_find(c, other);
    if (o < 0 || id == other) return false;
    u32 up = c->tree.v[o].up;
    int e = nest_end(c, o);
    return nest_move(c, &id, 1, up, over ? other : e < c->tree.n && c->tree.v[e].up == up ? c->tree.v[e].id : 0);
}

bool nest_group(Canvas *c, u32 group, const char *name, const u32 *id, int n)
{
    Group g = { .id = group };
    str_copy(g.name, sizeof g.name, name);
    int first = c->tree.n;
    for (int i = 0; i < n; i++) {
        int k = nest_find(c, id[i]);
        if (k < 0) return false;
        first = imin(first, k);
    }
    if (!n) first = 0;
    u32 up = n ? c->tree.v[first].up : 0;
    if (canvas_find_layer(c, up) >= 0) { first = nest_find(c, up); up = c->tree.v[first].up; }     /* there are no groups in a layer */
    vec_push(&c->group, g);
    Nested t = { .kind = NEST_GROUP, .id = group, .up = up };
    vec_insert(&c->tree, first, t);
    return !n || nest_move(c, id, n, group, 0);
}

void nest_ungroup(Canvas *c, u32 group)
{
    int i = nest_find(c, group), g = canvas_find_group(c, group);
    if (i < 0 || g < 0) return;
    for (int k = 0; k < c->tree.n; k++) if (c->tree.v[k].up == group) c->tree.v[k].up = c->tree.v[i].up;
    vec_remove(&c->tree, i);
    vec_remove(&c->group, g);
}
