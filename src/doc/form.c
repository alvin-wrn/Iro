#include "doc/form.h"
#include "doc/document.h"
#include "platform/win.h"

#define FURTHEST 100.                /* sizes: nothing goes further */
#define PLANE 1e6                    /* and pixels, in the drawing of a layer */
#define NODES 20000

Form *form_new(const Form *like)
{
    Form *f = mem_alloc(sizeof *f);
    if (like) *f = *like; else f->id = doc_new_id();
    f->refs = 1;
    f->node = mem_alloc((size_t)(f->nodes + 1) * sizeof *f->node);
    f->loop = mem_alloc((size_t)(f->loops + 1) * sizeof *f->loop);
    if (f->nodes) memcpy(f->node, like->node, (size_t)f->nodes * sizeof *f->node);
    if (f->loops) memcpy(f->loop, like->loop, (size_t)f->loops * sizeof *f->loop);
    return f;
}

void form_renew(Form *f)
{
    f->id = doc_new_id();
    for (int i = 0; i < f->nodes; i++) f->node[i].id = doc_new_id();
}

Form *form_ref(Form *f) { if (f) InterlockedIncrement(&f->refs); return f; }

void form_free(Form *f)
{
    if (!f || InterlockedDecrement(&f->refs)) return;
    mem_free(f->node);
    mem_free(f->loop);
    mem_free(f);
}

bool form_same(const Form *a, const Form *b)
{
    if (a->nodes != b->nodes || a->loops != b->loops || a->advance != b->advance) return false;
    for (int i = 0; i < a->nodes; i++) if (memcmp(a->node[i].p, b->node[i].p, sizeof a->node[i].p)) return false;
    for (int i = 0; i < a->loops; i++) if (a->loop[i].first != b->loop[i].first || a->loop[i].n != b->loop[i].n || a->loop[i].open != b->loop[i].open) return false;
    return true;
}

static bool straight(const FormNode *a, const FormNode *b)
{
    return a->p[NODE_OUT][0] == a->p[NODE_AT][0] && a->p[NODE_OUT][1] == a->p[NODE_AT][1] && b->p[NODE_IN][0] == b->p[NODE_AT][0] && b->p[NODE_IN][1] == b->p[NODE_AT][1];
}

void form_outline(const Form *f, Path *out)
{
    for (int i = 0; i < f->loops; i++) {
        const FormLoop l = f->loop[i];
        const FormNode *v = f->node + l.first;
        path_move(out, (float)v->p[NODE_AT][0], (float)v->p[NODE_AT][1]);
        for (int k = 0; k < l.n - l.open; k++) {
            const FormNode *a = &v[k], *b = &v[(k + 1) % l.n];
            if (!straight(a, b)) path_cubic(out, (float)a->p[NODE_OUT][0], (float)a->p[NODE_OUT][1], (float)b->p[NODE_IN][0], (float)b->p[NODE_IN][1], (float)b->p[NODE_AT][0], (float)b->p[NODE_AT][1]);
            else if (k + 1 < l.n) path_line(out, (float)b->p[NODE_AT][0], (float)b->p[NODE_AT][1]);
        }
        if (!l.open) path_close(out);
    }
}

bool form_box(const Form *f, double box[4])
{
    Path p = { 0 };
    path_reset(&p, .0005f);
    form_outline(f, &p);
    box[0] = box[1] = 1e9;
    box[2] = box[3] = -1e9;
    for (int i = 0; i < p.pt.n; i++) {
        box[0] = fmin(box[0], p.pt.v[i].x); box[1] = fmin(box[1], p.pt.v[i].y);
        box[2] = fmax(box[2], p.pt.v[i].x); box[3] = fmax(box[3], p.pt.v[i].y);
    }
    path_free(&p);
    if (box[2] > box[0] && box[3] > box[1]) return true;
    memset(box, 0, 4 * sizeof *box);
    return false;
}

/* ---- from a path ---- */

static double kept(const Form *f, double v) { const double most = f->plane ? PLANE : FURTHEST; return isfinite(v) ? fmin(most, fmax(-most, v)) : 0; }

static void end_loop(Form *f, int first, bool closed)
{
    int n = f->nodes - first;
    FormNode *v = f->node + first;
    /* the last one is often again the first */
    bool open = f->plane && !closed;
    if (!open && n > 1 && fabs(v[n - 1].p[NODE_AT][0] - v->p[NODE_AT][0]) < 1e-6 && fabs(v[n - 1].p[NODE_AT][1] - v->p[NODE_AT][1]) < 1e-6) {
        memcpy(v->p[NODE_IN], v[n - 1].p[NODE_IN], sizeof v->p[NODE_IN]);
        n--;
    }
    if (n < 2) { f->nodes = first; return; }
    f->nodes = first + n;
    f->loop = mem_realloc(f->loop, (size_t)(f->loops + 1) * sizeof *f->loop);
    f->loop[f->loops++] = (FormLoop){ first, n, open };
}

void form_take(Form *f, const Path *p, double sx, double sy, double dx, double dy)
{
    int first = f->nodes;
    bool closed = false;
    f->node = mem_realloc(f->node, (size_t)(f->nodes + 2 * p->piece.n + 1) * sizeof *f->node);
    for (int i = 0; i < p->piece.n && (f->plane || f->nodes < NODES); i++) {
        const PathPiece *s = &p->piece.v[i];
        double q[3][2];
        for (int k = 0; k < 3; k++) { q[k][0] = kept(f, sx * s->p[k].x + dx); q[k][1] = kept(f, sy * s->p[k].y + dy); }
        if (s->kind == 'Z') { closed = true; continue; }
        if (s->kind == 'M' || closed) {
            FormNode again = f->nodes > first ? f->node[first] : (FormNode){ .id = 0 };
            end_loop(f, first, closed);
            first = f->nodes;
            closed = false;
            FormNode *n = &f->node[f->nodes++];
            n->id = doc_new_id();
            for (int k = 0; k < 3; k++) memcpy(n->p[k], s->kind == 'M' ? q[2] : again.p[NODE_AT], sizeof n->p[k]);
            if (s->kind == 'M') continue;
        }
        FormNode *was = &f->node[f->nodes - 1], *n = &f->node[f->nodes++];
        if (s->kind == 'C') memcpy(was->p[NODE_OUT], q[0], sizeof q[0]);
        n->id = doc_new_id();
        memcpy(n->p[NODE_IN], s->kind == 'C' ? q[1] : q[2], sizeof q[1]);
        memcpy(n->p[NODE_AT], q[2], sizeof q[2]);
        memcpy(n->p[NODE_OUT], q[2], sizeof q[2]);
    }
    end_loop(f, first, closed);
}

void form_write(const Form *f, StrBuf *out)
{
    #define XY(q) (q)[0] + 0., (q)[1] + 0.
    for (int i = 0; i < f->loops; i++) {
        const FormLoop l = f->loop[i];
        const FormNode *v = f->node + l.first;
        sb_printf(out, "%sM%.7g %.7g", i ? " " : "", XY(v->p[NODE_AT]));
        for (int k = 0; k < l.n - l.open; k++) {
            const FormNode *a = &v[k], *b = &v[(k + 1) % l.n];
            if (!straight(a, b)) sb_printf(out, "C%.7g %.7g %.7g %.7g %.7g %.7g", XY(a->p[NODE_OUT]), XY(b->p[NODE_IN]), XY(b->p[NODE_AT]));
            else if (k + 1 < l.n) sb_printf(out, "L%.7g %.7g", XY(b->p[NODE_AT]));
        }
        if (!l.open) sb_puts(out, "Z");
    }
    #undef XY
}

Form *form_read(const char *d) { return form_read_as(d, false); }

Form *form_read_as(const char *d, bool plane)
{
    Form *f = form_new(NULL);
    f->plane = plane;
    Path p = { .keep = true };
    path_reset(&p, .01f);
    if (!strchr(d, '<')) path_svg(&p, d);
    else for (const char *s = d; *s; s++) {         /* every d="..." there is */
        if (*s != 'd' || s == d || !strchr(" \t\r\n", s[-1])) continue;
        const char *a = s + 1;
        while (*a == ' ') a++;
        if (*a++ != '=') continue;
        while (*a == ' ') a++;
        if (*a != '"' && *a != '\'') continue;
        const char *end = strchr(a + 1, *a);
        if (!end) break;
        size_t n = (size_t)(end - a - 1);
        char *one = mem_alloc(n + 1);
        memcpy(one, a + 1, n);
        path_svg(&p, one);
        mem_free(one);
        s = end;
    }
    form_take(f, &p, 1, 1, 0, 0);
    path_free(&p);
    if (f->loops) return f;
    form_free(f);
    return NULL;
}

/* ---- nodes ---- */

int form_loop_of(const Form *f, int node)
{
    for (int i = 0; i < f->loops; i++) if (node < f->loop[i].first + f->loop[i].n) return i;
    return -1;
}

int form_next(const Form *f, int node) { FormLoop l = f->loop[form_loop_of(f, node)]; return l.first + (node - l.first + 1) % l.n; }
int form_prev(const Form *f, int node) { FormLoop l = f->loop[form_loop_of(f, node)]; return l.first + (node - l.first + l.n - 1) % l.n; }

bool form_smooth(const Form *f, int node)
{
    const FormNode *n = &f->node[node];
    double ax = n->p[NODE_IN][0] - n->p[NODE_AT][0], ay = n->p[NODE_IN][1] - n->p[NODE_AT][1], bx = n->p[NODE_OUT][0] - n->p[NODE_AT][0], by = n->p[NODE_OUT][1] - n->p[NODE_AT][1];
    double la = hypot(ax, ay), lb = hypot(bx, by);
    return la > 1e-6 && lb > 1e-6 && ax * bx + ay * by < 0 && fabs(ax * by - ay * bx) < .02 * la * lb;
}

void form_set_smooth(Form *f, int node, bool on)
{
    FormNode *n = &f->node[node];
    if (!on) { for (int k = 0; k < 2; k++) n->p[NODE_IN][k] = n->p[NODE_OUT][k] = n->p[NODE_AT][k]; return; }
    /* along the line between those at its sides, a third of the way to each one */
    const FormLoop l_ = f->loop[form_loop_of(f, node)];
    bool head = l_.open && node == l_.first, tail = l_.open && node == l_.first + l_.n - 1;
    const double *o = n->p[NODE_AT], *a = head ? o : f->node[form_prev(f, node)].p[NODE_AT], *b = tail ? o : f->node[form_next(f, node)].p[NODE_AT];
    double x = b[0] - a[0], y = b[1] - a[1], l = hypot(x, y);
    if (l < 1e-9) { x = 1; y = 0; } else { x /= l; y /= l; }
    double la = hypot(a[0] - o[0], a[1] - o[1]) / 3, lb = hypot(b[0] - o[0], b[1] - o[1]) / 3;
    n->p[NODE_IN][0] = o[0] - x * la; n->p[NODE_IN][1] = o[1] - y * la;
    n->p[NODE_OUT][0] = o[0] + x * lb; n->p[NODE_OUT][1] = o[1] + y * lb;
}

void form_drag(Form *f, int node, int part, double x, double y, bool alone)
{
    FormNode *n = &f->node[node];
    bool smooth = !alone && form_smooth(f, node);
    x = kept(f, x);
    y = kept(f, y);
    if (part == NODE_AT) {
        double dx = x - n->p[NODE_AT][0], dy = y - n->p[NODE_AT][1];
        for (int k = 0; k < 3; k++) { n->p[k][0] = kept(f, n->p[k][0] + dx); n->p[k][1] = kept(f, n->p[k][1] + dy); }
        return;
    }
    double *other = n->p[NODE_IN + NODE_OUT - part], far_ = hypot(other[0] - n->p[NODE_AT][0], other[1] - n->p[NODE_AT][1]);
    n->p[part][0] = x;
    n->p[part][1] = y;
    double l = hypot(x - n->p[NODE_AT][0], y - n->p[NODE_AT][1]);
    if (smooth && l > 1e-6) for (int k = 0; k < 2; k++) other[k] = n->p[NODE_AT][k] - (n->p[part][k] - n->p[NODE_AT][k]) / l * far_;
}

int form_split(Form *f, int node, double t)
{
    int next = form_next(f, node), loop = form_loop_of(f, node);
    double c[4][2], a[2], b[2], m[2], d[2], e[2];
    bool line = straight(&f->node[node], &f->node[next]);
    memcpy(c[0], f->node[node].p[NODE_AT], sizeof c[0]);
    memcpy(c[1], f->node[node].p[NODE_OUT], sizeof c[1]);
    memcpy(c[2], f->node[next].p[NODE_IN], sizeof c[2]);
    memcpy(c[3], f->node[next].p[NODE_AT], sizeof c[3]);
    FormNode n = { .id = doc_new_id() };
    for (int k = 0; k < 2; k++) {
        a[k] = c[0][k] + (c[1][k] - c[0][k]) * t;
        m[k] = c[1][k] + (c[2][k] - c[1][k]) * t;
        b[k] = c[2][k] + (c[3][k] - c[2][k]) * t;
        d[k] = a[k] + (m[k] - a[k]) * t;
        e[k] = m[k] + (b[k] - m[k]) * t;
        n.p[NODE_IN][k] = d[k];
        n.p[NODE_OUT][k] = e[k];
        n.p[NODE_AT][k] = d[k] + (e[k] - d[k]) * t;
        if (line) n.p[NODE_IN][k] = n.p[NODE_AT][k] = n.p[NODE_OUT][k] = c[0][k] + (c[3][k] - c[0][k]) * t;
    }
    if (!line) {
        memcpy(f->node[node].p[NODE_OUT], a, sizeof a);
        memcpy(f->node[next].p[NODE_IN], b, sizeof b);
    }
    f->node = mem_realloc(f->node, (size_t)(f->nodes + 1) * sizeof *f->node);
    memmove(f->node + node + 2, f->node + node + 1, (size_t)(f->nodes - node - 1) * sizeof *f->node);
    f->node[node + 1] = n;
    f->nodes++;
    f->loop[loop].n++;
    for (int i = loop + 1; i < f->loops; i++) f->loop[i].first++;
    return node + 1;
}

void form_drop(Form *f, const u8 *gone)
{
    int to = 0, loops = 0;
    for (int i = 0; i < f->loops; i++) {
        FormLoop l = f->loop[i];
        int first = to, left = 0;
        for (int k = 0; k < l.n; k++) left += !gone[l.first + k];
        for (int k = 0; left > 1 && k < l.n; k++) if (!gone[l.first + k]) f->node[to++] = f->node[l.first + k];
        if (to > first) f->loop[loops++] = (FormLoop){ first, to - first, l.open };
    }
    f->nodes = to;
    f->loops = loops;
}

void form_add_circle(Form *f, double x, double y, double r)
{
    static const double way[4][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };
    double h = r * .5522847498;
    f->node = mem_realloc(f->node, (size_t)(f->nodes + 4) * sizeof *f->node);
    f->loop = mem_realloc(f->loop, (size_t)(f->loops + 1) * sizeof *f->loop);
    f->loop[f->loops++] = (FormLoop){ f->nodes, 4 };
    for (int i = 0; i < 4; i++) {
        const double *w = way[i], *q = way[(i + 1) & 3];
        double ax = x + w[0] * r, ay = y + w[1] * r;
        f->node[f->nodes++] = (FormNode){ { { ax - q[0] * h, ay - q[1] * h }, { ax, ay }, { ax + q[0] * h, ay + q[1] * h } }, doc_new_id() };
    }
}

static void at(const FormNode *a, const FormNode *b, double t, double o[2])
{
    double u = 1 - t;
    for (int k = 0; k < 2; k++) o[k] = u * u * u * a->p[NODE_AT][k] + 3 * u * u * t * a->p[NODE_OUT][k] + 3 * u * t * t * b->p[NODE_IN][k] + t * t * t * b->p[NODE_AT][k];
}

double form_closest(const Form *f, double x, double y, int *node, double *t)
{
    double best = 1e300, o[2];
    *node = -1;
    for (int i = 0; i < f->nodes; i++) {
        const FormLoop l = f->loop[form_loop_of(f, i)];
        if (l.open && i == l.first + l.n - 1) continue;
        const FormNode *a = &f->node[i], *b = &f->node[form_next(f, i)];
        bool line = straight(a, b);
        FormNode p = *a, q = *b;
        if (line) for (int k = 0; k < 2; k++) {     /* at an even pace */
            p.p[NODE_OUT][k] += (b->p[NODE_AT][k] - a->p[NODE_AT][k]) / 3;
            q.p[NODE_IN][k] += (a->p[NODE_AT][k] - b->p[NODE_AT][k]) / 3;
        }
        double lo = 0, own = 1e300;
        for (int k = 0; k <= 24; k++) {
            at(&p, &q, k / 24., o);
            double d = hypot(o[0] - x, o[1] - y);
            if (d < own) { own = d; lo = k / 24.; }
        }
        for (double step = 1 / 48.; step > 1e-5; step /= 2) for (int s = -1; s < 2; s += 2) {
            double u = fmin(1, fmax(0, lo + s * step));
            at(&p, &q, u, o);
            double d = hypot(o[0] - x, o[1] - y);
            if (d < own) { own = d; lo = u; }
        }
        if (own < best) { best = own; *node = i; *t = lo; }
    }
    return best;
}
