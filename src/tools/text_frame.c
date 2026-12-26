/* The box of a text, and the curve or the outline where it goes, on the canvas: they are changed
   there while the text is written, and the text follows. */
#include "canvas/view.h"
#include "doc/shape.h"
#include "doc/transform.h"
#include "tools/text_edit.h"
#include "tools/vector.h"

static struct { enum { NOTHING, WIDE, HIGH, BOTH, NODE } what; int node, part; Form *from; double box[4], dx, dy; } held;

static bool apart(const FormNode *n, int part) { return n->p[part][0] != n->p[NODE_AT][0] || n->p[part][1] != n->p[NODE_AT][1]; }

/* In the plane of the text. */
static void box_of(const Origin *o, const Typeset *t, double b[4])
{
    double x[2], y[2];
    typeset_to(t, t->box[0], t->box[1], &x[0], &y[0]);
    typeset_to(t, t->box[2], t->box[3], &x[1], &y[1]);
    b[0] = fmin(x[0], x[1]); b[2] = fmax(x[0], x[1]);
    b[1] = fmin(y[0], y[1]); b[3] = fmax(y[0], y[1]);
    if (o->wide > 0) { b[0] = 0; b[2] = o->wide; }
    if (o->high > 0) { b[1] = 0; b[3] = o->high; }
}

void frame_size(Origin *o, double wide, double high, const Typeset *t)
{
    if (t && o->place == TEXT_FREE) {
        double b[4], x = 0, y = 0, side = o->align == TEXT_LEFT ? 0 : o->align == TEXT_CENTER ? .5 : 1;
        box_of(o, t, b);
        /* a box begins at 0, and what has none, where its first line does */
        if (wide > 0 && !(o->wide > 0)) x = b[0];
        if (high > 0 && !(o->high > 0)) y = b[1];
        if (!(wide > 0) && o->wide > 0) x = !t->columns ? o->wide * side : o->rightward ? t->down : o->wide - t->up;
        if (!(high > 0) && o->high > 0) y = t->columns ? o->high * side : t->up;
        Affine m;
        const double by[9] = { 1, 0, x, 0, 1, y };
        memcpy(m.m, o->m, sizeof m.m);
        memcpy(o->m, affine_after(&m, by).m, sizeof o->m);
    }
    o->wide = wide;
    o->high = high;
}

Origin *frame_place(const Origin *o, TextPlace place, const Typeset *t)
{
    if (place == TEXT_FREE || !t) return origin_railed(o, TEXT_FREE, NULL);
    Origin like = *o;
    double b[4] = { 0 }, x0 = t->box[0], x1 = fmax(t->box[2], x0 + 4 * o->size), h = (x1 - x0) * .2;
    Form *f;
    if (!t->rail) box_of(o, t, b);
    if (place == TEXT_ALONG) {          /* an arc over where it was */
        const double base = !t->rail && (t->columns ? o->wide : o->high) > 0 ? (t->box[1] + t->box[3] + h) / 2 : 0;        /* in the middle of the box it had */
        const double flat[3][2] = { { x0, base }, { (x0 + x1) / 2, base - h }, { x1, base } };
        double p[3][2];
        for (int i = 0; i < 3; i++) if (t->rail) { p[i][0] = flat[i][0]; p[i][1] = flat[i][1]; } else typeset_to(t, flat[i][0], flat[i][1], &p[i][0], &p[i][1]);
        const double rx = (p[2][0] - p[0][0]) * .28, ry = (p[2][1] - p[0][1]) * .28, ux = p[1][0] - (p[0][0] + p[2][0]) / 2, uy = p[1][1] - (p[0][1] + p[2][1]) / 2;
        f = shape_line(p[0][0], p[0][1], p[2][0], p[2][1]);
        int k = form_split(f, 0, .5);
        FormNode *n = f->node;
        n[k].p[NODE_AT][0] = p[1][0]; n[k].p[NODE_AT][1] = p[1][1];
        n[k].p[NODE_IN][0] = p[1][0] - rx; n[k].p[NODE_IN][1] = p[1][1] - ry;
        n[k].p[NODE_OUT][0] = p[1][0] + rx; n[k].p[NODE_OUT][1] = p[1][1] + ry;
        n[0].p[NODE_OUT][0] = p[0][0] + rx * .5 + ux * .6; n[0].p[NODE_OUT][1] = p[0][1] + ry * .5 + uy * .6;
        n[2].p[NODE_IN][0] = p[2][0] - rx * .5 + ux * .6; n[2].p[NODE_IN][1] = p[2][1] - ry * .5 + uy * .6;
        like.slide = like.rise = 0;
    } else {
        double w = o->wide > 0 ? o->wide : fmax(b[2] - b[0], 4 * o->size), hi = o->high > 0 ? o->high : fmax(b[3] - b[1], w * .7), x = (b[0] + b[2]) / 2, y = (b[1] + b[3]) / 2;
        f = shape_ellipse(x - w / 2, y - hi / 2, x + w / 2, y + hi / 2);
        like.align = TEXT_CENTER;
        like.stand = TEXT_MIDDLE;
    }
    Origin *made = origin_railed(&like, place, f);
    form_free(f);
    return made;
}

/* ---- the mouse ---- */

static bool near_(const double m[9], double u, double v, float reach)
{
    double x, y;
    return affine_at(m, u, v, &x, &y) && hypotf(view_x(x, y) - in.x, view_y(x, y) - in.y) < dp(reach);
}

static int over_box(const Origin *o, const Typeset *t, double b[4])
{
    if (!t || o->place || !(o->wide > 0 || o->high > 0)) return NOTHING;
    box_of(o, t, b);
    return near_(o->m, b[2], b[3], 7) ? BOTH : near_(o->m, b[2], (b[1] + b[3]) / 2, 7) ? WIDE : near_(o->m, (b[0] + b[2]) / 2, b[3], 7) ? HIGH : NOTHING;
}

/* What pulls goes after the nodes: at first they may be in the same place. */
static int over_node(const Origin *o, int *part)
{
    const Form *f = origin_drawn(o);
    for (int pass = 0; f && pass < 2; pass++) for (int i = 0; i < f->nodes; i++) for (int k = 0; k < 3; k++)
        if ((k == NODE_AT) == !pass && (k == NODE_AT || apart(&f->node[i], k)) && near_(o->m, f->node[i].p[k][0], f->node[i].p[k][1], 7)) { *part = k; return i; }
    return -1;
}

bool frame_down(const ToolEvent *e)
{
    const Layer *l;
    const Origin o = text_subject(&l);
    double x, y;
    if ((!l && !text_writing()) || (l && layer_still(l)) || !vector_back(o.m, e->x, e->y, &x, &y)) return false;
    held.what = over_box(&o, text_laid(), held.box);
    held.dx = held.box[2] - x;
    held.dy = held.box[3] - y;
    if (held.what) return true;
    int i = over_node(&o, &held.part);
    if (i < 0) return false;
    held.what = NODE;
    held.node = i;
    held.from = form_new(o.rail);
    held.dx = o.rail->node[i].p[held.part][0] - x;
    held.dy = o.rail->node[i].p[held.part][1] - y;
    return true;
}

bool frame_move(const ToolEvent *e)
{
    if (!held.what) return false;
    const Layer *l;
    Origin o = text_subject(&l);
    double x, y;
    if (!vector_back(o.m, e->x, e->y, &x, &y)) return true;
    x += held.dx;
    y += held.dy;
    if (held.what == NODE) {
        if (!o.rail || held.node >= held.from->nodes) return true;
        Form *f = form_new(held.from);
        form_drag(f, held.node, held.part, x, y, in.alt);
        if (!form_same(f, o.rail)) { o.rail = f; text_apply(&o, NULL); }
        form_free(f);
        return true;
    }
    const Typeset *t = text_laid();
    double b[4];
    if (!t) return true;                /* until what was asked before is seen */
    box_of(&o, t, b);
    double w = held.what == HIGH ? o.wide : fmax(4, floor(x - b[0] + .5)), h = held.what == WIDE ? o.high : fmax(4, floor(y - b[1] + .5));
    if (w == o.wide && h == o.high) return true;
    frame_size(&o, w, h, t);
    text_apply(&o, NULL);
    return true;
}

bool frame_up(void)
{
    bool was = held.what != NOTHING;
    form_free(held.from);
    memset(&held, 0, sizeof held);
    return was;
}

static void knob(const double m[9], double u, double v, float size, bool round, u32 color)
{
    double x, y;
    if (affine_at(m, u, v, &x, &y)) vector_knob(x, y, size, round, color);
}

static void line(const double m[9], double a, double b, double c, double d)
{
    double x0, y0, x1, y1;
    if (affine_at(m, a, b, &x0, &y0) && affine_at(m, c, d, &x1, &y1)) draw_line(view_x(x0, y0), view_y(x0, y0), view_x(x1, y1), view_y(x1, y1), 1, color_alpha(theme.accent, .7f));
}

bool frame_over(const ToolEvent *e, bool here)
{
    (void)e;
    const Layer *l;
    const Origin o = text_subject(&l);
    const Typeset *t = text_laid();
    double b[4];
    int part = 0;
    if ((!l && !text_writing()) || (l && layer_unseen(l))) return false;
    const Form *f = origin_drawn(&o);
    if (f) {
        int hot = held.what == NODE ? held.node : here ? over_node(&o, &part) : -1;
        if (held.what == NODE) part = held.part;
        vector_draw(f, 0, o.m, theme.accent);
        for (int i = 0; i < f->nodes; i++) {
            const FormNode *n = &f->node[i];
            for (int k = 0; k < 3; k += 2) if (apart(n, k)) {
                line(o.m, n->p[NODE_AT][0], n->p[NODE_AT][1], n->p[k][0], n->p[k][1]);
                knob(o.m, n->p[k][0], n->p[k][1], hot == i && part == k ? 4 : 3, true, theme.accent);
            }
            knob(o.m, n->p[NODE_AT][0], n->p[NODE_AT][1], hot == i && part == NODE_AT ? 4.5f : 3.5f, form_smooth(f, i), 0xFFFFFFFF);
        }
        return hot >= 0;
    }
    int hot = over_box(&o, t, b);
    if (held.what) hot = held.what; else if (!here) hot = NOTHING;
    if (!t || !(o.wide > 0 || o.high > 0)) return false;
    box_of(&o, t, b);
    line(o.m, b[0], b[1], b[2], b[1]); line(o.m, b[2], b[1], b[2], b[3]);
    line(o.m, b[2], b[3], b[0], b[3]); line(o.m, b[0], b[3], b[0], b[1]);
    knob(o.m, b[2], (b[1] + b[3]) / 2, hot == WIDE ? 4.5f : 3.5f, false, 0xFFFFFFFF);
    knob(o.m, (b[0] + b[2]) / 2, b[3], hot == HIGH ? 4.5f : 3.5f, false, 0xFFFFFFFF);
    knob(o.m, b[2], b[3], hot == BOTH ? 4.5f : 3.5f, false, 0xFFFFFFFF);
    return hot != NOTHING;
}

bool frame_drawing(const ToolEvent *e, TextPlace *place, double *along)
{
    const Layer *l = vector_layer();
    double x, y, t, u, v;
    int node;
    if (!l || layer_unseen(l) || in.alt || !vector_back(l->origin->m, e->x, e->y, &x, &y)) return false;
    const Form *f = origin_shape(l->origin);
    Rail *r = rail_new(f);
    if (!r) return false;
    double p[2], w[2], away;
    rail_near(r, x, y, along, &away);
    rail_at(r, *along, p, w);
    double length = rail_length(r);
    rail_free(r);
    if (*along < length * .04) *along = 0;
    *place = TEXT_ALONG;
    if (affine_at(l->origin->m, p[0], p[1], &u, &v) && hypotf(view_x(u, v) - e->sx, view_y(u, v) - e->sy) < dp(6)) return true;
    *place = TEXT_INSIDE;
    if (form_closest(f, x, y, &node, &t) > 1e6) return false;
    return !f->loop[0].open && shape_holds(f, x, y);
}
