#include "doc/shape.h"
#include "core/str.h"
#include "doc/document.h"
#include "doc/transform.h"
#include "gfx/widen.h"

const char *const cap_ids[CAPS] = { "butt", "round", "square" }, *const join_ids[JOINS] = { "miter", "round", "bevel" };

Origin *shape_origin(const Origin *like, Form *f, const char *name)
{
    Origin o = *like;
    Variant v = { f, false };
    origin_bare(&o);
    o.kind = ORIGIN_SHAPE;
    o.res[0] = 0;
    o.form = &v;
    o.forms = 1;
    if (name) str_copy(o.family, sizeof o.family, name);
    return origin_new(&o, NULL);
}

Form *shape_empty(void) { Form *f = form_new(NULL); f->plane = true; return f; }

static void node(Form *f, double x, double y, double hx, double hy)
{
    f->node = mem_realloc(f->node, (size_t)(f->nodes + 1) * sizeof *f->node);
    f->node[f->nodes++] = (FormNode){ { { x - hx, y - hy }, { x, y }, { x + hx, y + hy } }, doc_new_id() };
}

static Form *looped(Form *f, bool open)
{
    f->loop = mem_realloc(f->loop, sizeof *f->loop);
    f->loop[0] = (FormLoop){ 0, f->nodes, open };
    f->loops = 1;
    return f;
}

Form *shape_box(double x0, double y0, double x1, double y1)
{
    Form *f = shape_empty();
    node(f, x0, y0, 0, 0);
    node(f, x1, y0, 0, 0);
    node(f, x1, y1, 0, 0);
    node(f, x0, y1, 0, 0);
    return looped(f, false);
}

Form *shape_ellipse(double x0, double y0, double x1, double y1)
{
    Form *f = shape_empty();
    double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = fabs(x1 - x0) / 2, ry = fabs(y1 - y0) / 2, k = .5522847498;
    node(f, cx + rx, cy, 0, ry * k);
    node(f, cx, cy + ry, -rx * k, 0);
    node(f, cx - rx, cy, 0, -ry * k);
    node(f, cx, cy - ry, rx * k, 0);
    return looped(f, false);
}

Form *shape_star(double x, double y, double r, int tips, double inner, double angle)
{
    Form *f = shape_empty();
    bool star = inner < 1;
    int n = tips * (star ? 2 : 1);
    for (int i = 0; i < n; i++) {
        double a = (angle - 90) * acos(-1) / 180 + i * 2 * acos(-1) / n, k = star && i & 1 ? r * inner : r;
        node(f, x + cos(a) * k, y + sin(a) * k, 0, 0);
    }
    return looped(f, false);
}

Form *shape_line(double x0, double y0, double x1, double y1)
{
    Form *f = shape_empty();
    node(f, x0, y0, 0, 0);
    node(f, x1, y1, 0, 0);
    return looped(f, true);
}

static bool side(const FormNode *a, const FormNode *b)
{
    return !memcmp(a->p[NODE_OUT], a->p[NODE_AT], sizeof a->p[0]) && !memcmp(b->p[NODE_IN], b->p[NODE_AT], sizeof b->p[0]);
}

Form *shape_rounded(const Form *f, double radius)
{
    if (!(radius > 0)) return form_ref((Form *)f);
    Form *to = form_new(f);
    to->node = mem_realloc(to->node, (size_t)(2 * f->nodes + 1) * sizeof *to->node);
    to->nodes = 0;
    for (int i = 0; i < f->loops; i++) {
        const FormLoop l = f->loop[i];
        const FormNode *v = f->node + l.first;
        int first = to->nodes;
        for (int k = 0; k < l.n; k++) {
            const FormNode *n = &v[k], *a = &v[(k + l.n - 1) % l.n], *b = &v[(k + 1) % l.n];
            const double *o = n->p[NODE_AT];
            double ux = a->p[NODE_AT][0] - o[0], uy = a->p[NODE_AT][1] - o[1], wx = b->p[NODE_AT][0] - o[0], wy = b->p[NODE_AT][1] - o[1], lu = hypot(ux, uy), lw = hypot(wx, wy);
            bool end = l.open && (!k || k == l.n - 1);
            to->node[to->nodes++] = *n;
            if (end || l.n < 3 || lu < 1e-9 || lw < 1e-9 || !side(a, n) || !side(n, b)) continue;
            ux /= lu; uy /= lu; wx /= lw; wy /= lw;
            double angle = acos(fmax(-1, fmin(1, ux * wx + uy * wy))), t = tan(angle / 2);
            if (angle < 1e-4 || angle > acos(-1) - 1e-4) continue;
            /* each side is for two corners */
            double cut = fmin(radius / t, fmin(lu, lw) / 2), r = cut * t, h = 4. / 3 * tan((acos(-1) - angle) / 4) * r;
            FormNode *p = &to->node[to->nodes - 1], *q = &to->node[to->nodes++];
            *q = *n;
            p->p[NODE_AT][0] = p->p[NODE_IN][0] = o[0] + ux * cut; p->p[NODE_AT][1] = p->p[NODE_IN][1] = o[1] + uy * cut;
            q->p[NODE_AT][0] = q->p[NODE_OUT][0] = o[0] + wx * cut; q->p[NODE_AT][1] = q->p[NODE_OUT][1] = o[1] + wy * cut;
            p->p[NODE_OUT][0] = p->p[NODE_AT][0] - ux * h; p->p[NODE_OUT][1] = p->p[NODE_AT][1] - uy * h;
            q->p[NODE_IN][0] = q->p[NODE_AT][0] - wx * h; q->p[NODE_IN][1] = q->p[NODE_AT][1] - wy * h;
        }
        to->loop[i] = (FormLoop){ first, to->nodes - first, l.open };
    }
    return to;
}

static void curves(const Origin *o, Path *p)
{
    const Form *f = origin_shape(o);
    if (!f) return;
    Form *r = shape_rounded(f, o->round);
    form_outline(r, p);
    form_free(r);
}

void shape_filled(const Origin *o, float tol, Path *out)
{
    (void)tol;
    if (o->color >> 24) curves(o, out);
}

void shape_lined(const Origin *o, float tol, Path *out)
{
    if (!(o->line > 0) || !(o->ink >> 24)) return;
    Path p = { 0 };
    path_reset(&p, tol);
    curves(o, &p);
    path_widen(&p, (float)o->line, (WidenCap)o->cap, (WidenJoin)o->join, tol, out);
    path_free(&p);
}

Form *shape_through(const Form *f, const double m[9])
{
    Form *n = form_new(f);
    form_renew(n);
    n->plane = true;
    for (int i = 0; i < n->nodes; i++) for (int k = 0; k < 3; k++) {
        double x, y;
        if (affine_at(m, n->node[i].p[k][0], n->node[i].p[k][1], &x, &y)) { n->node[i].p[k][0] = x; n->node[i].p[k][1] = y; }
    }
    return n;
}

bool shape_holds(const Form *f, double x, double y)
{
    Path p = { 0 };
    bool in = false;
    path_reset(&p, .25f);
    form_outline(f, &p);
    for (int q = 0; q < p.sub.n; q++) for (int i = 0, n = p.sub.v[q].n; i < n; i++) {
        const Pt a = p.pt.v[p.sub.v[q].first + i], b = p.pt.v[p.sub.v[q].first + (i + 1) % n];
        if ((a.y <= y) != (b.y <= y) && a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y) > x) in = !in;
    }
    path_free(&p);
    return in;
}