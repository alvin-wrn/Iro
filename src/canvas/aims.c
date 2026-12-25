#include "canvas/aims.h"
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "doc/refs.h"

static Aims list;

static Aim of_spot(const RefFrame *f, double aspect, End end, int spot)
{
    Aim a = { .end = end, .line = refs_is_line(spot), .ref = true, .group = refs_group(spot) };
    double angle;
    refs_place(f, aspect, spot, &a.x, &a.y, &angle);
    a.end.x = a.x;
    a.end.y = a.y;
    a.end.angle = angle;
    if (a.line) a.g = guide_line(a.x, a.y, angle);
    return a;
}

static End of_canvas(int spot) { return (End){ .kind = spot ? END_CANVAS : END_ORIGIN, .part = spot }; }

static void add_refs(const RefFrame *f, double aspect, int marks, u32 layer)
{
    for (int k = 0; k < SPOTS; k++)
        if (marks >> refs_group(k) & 1) vec_push(&list, of_spot(f, aspect, layer ? (End){ .kind = END_LAYER, .id = layer, .part = k + 1 } : of_canvas(k), k));
}

const Aims *aims_of(const Canvas *c, double aspect, bool guides, bool refs)
{
    RefFrame f;
    list.n = 0;
    for (int i = 0; guides && assist.guides && i < c->guide.n; i++) {
        const Guide *g = &c->guide.v[i];
        if (guide_unseen(g)) continue;
        Aim a = { .end = { .kind = END_GUIDE, .id = g->id }, .line = true, .x = g->x, .y = g->y, .g = *g };
        vec_push(&list, a);
        a.line = false;
        for (int k = guide_next_key(g, 0); k; k = guide_next_key(g, k)) if (guide_key(g, aspect, k, &a.x, &a.y)) { a.end.part = k; vec_push(&list, a); }
    }
    if (!refs) return &list;
    refs_canvas(c, &f);
    add_refs(&f, aspect, c->marks, 0);
    for (int i = 0; i < c->layer.n; i++) if (c->layer.v[i].marks && !layer_unseen(&c->layer.v[i]) && refs_known(c, &c->layer.v[i], &f)) add_refs(&f, aspect, c->layer.v[i].marks, c->layer.v[i].id);
    return &list;
}

static float away(double x, double y) { return hypotf(view_x(x, y) - in.x, view_y(x, y) - in.y); }

bool aims_at(const Canvas *c, double aspect, float reach, bool (*good)(const Canvas *c, const Aim *a), Aim *out)
{
    const Aims *all = aims_of(c, aspect, true, true);
    float best = reach * 1.4f;
    int found = -1;
    double x, y, mx = view_back_x(in.x, in.y), my = view_back_y(in.x, in.y);
    for (int i = 0; i < all->n; i++) {
        float d = all->v[i].line ? best : away(all->v[i].x, all->v[i].y);
        if (d < best && (!good || good(c, &all->v[i]))) { best = d; found = i; }
    }
    if (found < 0) best = reach;
    for (int i = 0, was = found; was < 0 && i < all->n; i++) {
        if (!all->v[i].line) continue;
        guide_closest(&all->v[i].g, aspect, mx, my, &x, &y);
        float d = away(x, y);
        if (d < best && (!good || good(c, &all->v[i]))) { best = d; found = i; }
    }
    if (found >= 0) *out = all->v[found];
    return found >= 0;
}

bool aims_find(const Canvas *c, double aspect, const End *e, Aim *out)
{
    RefFrame f;
    if (e->kind == END_GUIDE) {
        int i = canvas_find_guide(c, e->id);
        if (i < 0) return false;
        const Guide *g = &c->guide.v[i];
        *out = (Aim){ .end = *e, .line = !e->part, .x = g->x, .y = g->y, .g = *g };
        return !e->part || guide_key(g, aspect, e->part, &out->x, &out->y);
    }
    if (e->kind == END_LAYER) {
        int i = canvas_find_layer(c, e->id);
        if (i < 0) return false;
        if (!e->part || !refs_known(c, &c->layer.v[i], &f)) { *out = (Aim){ .end = *e, .x = e->x, .y = e->y }; return e->part <= SPOT_LEFT && (e->x || e->y); }
        *out = of_spot(&f, aspect, *e, e->part - 1);
        return true;
    }
    if (e->kind >= END_KINDS) return false;
    refs_canvas(c, &f);
    *out = of_spot(&f, aspect, *e, e->kind == END_ORIGIN ? 0 : e->part);
    return true;
}

/* ---- drawing ---- */

static void one_box(const RefFrame *f, double aspect, int marks)
{
    double at[2][2], x, y, angle;
    for (int k = SPOT_LEFT; k < SPOTS; k++) {
        if (!(marks >> refs_group(k) & 1)) continue;
        refs_ends(f, k, at);
        guides_thread(at[0][0], at[0][1], at[1][0], at[1][1], REFS_COLOR);
    }
    for (int k = 0; k < SPOT_LEFT; k++) {
        if (!(marks >> refs_group(k) & 1)) continue;
        refs_place(f, aspect, k, &x, &y, &angle);
        guides_dot(x, y, 3, REFS_COLOR);
    }
}

void aims_draw(const Canvas *c, double aspect)
{
    RefFrame f;
    refs_canvas(c, &f);
    if (c->marks) one_box(&f, aspect, c->marks);
    for (int i = 0; i < c->layer.n; i++) if (c->layer.v[i].marks && !layer_unseen(&c->layer.v[i]) && refs_known(c, &c->layer.v[i], &f)) one_box(&f, aspect, c->layer.v[i].marks);
}

void aims_mark(const Aim *a, double aspect, u32 color)
{
    if (a->line) guides_shape(&a->g, aspect, color); else guides_dot(a->x, a->y, 5, color);
}
