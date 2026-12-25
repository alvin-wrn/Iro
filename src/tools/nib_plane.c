#include "tools/nib_plane.h"
#include "doc/pieces.h"
#include "gfx/trace.h"
#include "ui/widgets.h"

#define MARGIN 1.3                      /* how much is seen around: the shape is not against the edge */

PlaneLook plane_look = { PLANE_NODES, false, 0 };

static VEC(u32) nodes[2];               /* those chosen */
/* The middle of what is seen and how much of the plane there is from it to the nearest side, before coming nearer. */
static struct { const Nib *of; double x, y, half, zoom; } eye[2];
static struct { const Nib *of; u32 tex, rev, epoch, back; float s, x, y; int w, h; } seen[2];

typedef enum { NOTHING, NODES, PULL, BOX, FIGURE, HAND, PAN } What;
static struct { What what; int part; u32 me, node;      /* me: the plane it began in, as the same brush may be seen in two */ bool moved, takes; double x, y; float mx, my; Nib *from; } held;
static VEC(Pt) line;                    /* what the hand draws, or the corners there are so far */
static int line_of = -1;                /* whose corners */
static bool line_takes;

typedef struct { Rect r; float s, x, y; } Plane;        /* pixels for 1, and where 0, 0 is */
static float px(const Plane *p, double x) { return p->x + (float)x * p->s; }
static float py(const Plane *p, double y) { return p->y + (float)y * p->s; }
static double back_x(const Plane *p, float x) { return (x - p->x) / p->s; }
static double back_y(const Plane *p, float y) { return (y - p->y) / p->s; }

static void look_at(int id, const Nib *n)
{
    double cx = n->x0 + n->cx * n->cell, cy = n->y0 + n->cy * n->cell, half = nib_wide(n);
    eye[id].zoom = 1;
    eye[id].x = eye[id].y = 0;
    eye[id].half = 1;
    if (half <= 0 || (hypot(cx, cy) < .3 && half > .5 && half < 1.45)) return;
    eye[id].x = cx;
    eye[id].y = cy;
    eye[id].half = half;
}

static Plane plane_of(Rect r, int id)
{
    Plane p = { .r = r };
    p.s = (float)(fmin2(rect_w(r), rect_h(r)) / 2 / (eye[id].half * MARGIN) * eye[id].zoom);
    p.x = (r.x0 + r.x1) / 2 - (float)eye[id].x * p.s;
    p.y = (r.y0 + r.y1) / 2 - (float)eye[id].y * p.s;
    return p;
}

/* ---- what is chosen ---- */

static bool is_on(int id, u32 node) { for (int i = 0; i < nodes[id].n; i++) if (nodes[id].v[i] == node) return true; return false; }
static void turn(int id, u32 node) { for (int i = 0; i < nodes[id].n; i++) if (nodes[id].v[i] == node) { vec_remove(&nodes[id], i); return; } vec_push(&nodes[id], node); }
static bool pulls(const FormNode *n, int part) { return n->p[part][0] != n->p[NODE_AT][0] || n->p[part][1] != n->p[NODE_AT][1]; }

static void tidy(int id, const Form *f)
{
    for (int i = nodes[id].n - 1; i >= 0; i--) {
        int k = 0;
        while (k < f->nodes && f->node[k].id != nodes[id].v[i]) k++;
        if (k == f->nodes) vec_remove(&nodes[id], i);
    }
}

static int under(const Plane *p, int id, const Form *f, int *part)
{
    float best = dp(8);
    int at = -1;
    for (int pass = 0; pass < 2 && at < 0; pass++)
        for (int i = 0; i < f->nodes; i++) for (int k = 0; k < 3; k++) {
            if ((k == NODE_AT) != pass || (!pass && (!is_on(id, f->node[i].id) || !pulls(&f->node[i], k)))) continue;
            float d = hypotf(px(p, f->node[i].p[k][0]) - in.x, py(p, f->node[i].p[k][1]) - in.y);
            if (d < best) { best = d; at = i; *part = k; }
        }
    return at;
}

/* It takes f. Each piece goes on adding or taking out, whatever is done to its nodes. */
static void put(int id, Nib **nib, const Nib *from, Form *f)
{
    if (from->form && from->form->loops == f->loops) for (int i = 0; i < f->loops; i++) piece_set(f, i, piece_adds(from->form, i));
    Nib *now = nib_curved(f, from);
    nib_free(*nib);
    *nib = now;
    eye[id].of = now;                   /* it is looked at from where it was */
    ui_dirty_all();
}

bool nib_plane_some(int id) { return nodes[id].n > 0; }

void nib_plane_drop(int id, Nib **nib, PlaneChange change)
{
    const Form *f = (*nib)->form;
    u8 *gone = mem_alloc((size_t)f->nodes + 1);
    bool any = false;
    for (int i = 0; i < f->nodes; i++) any |= gone[i] = is_on(id, f->node[i].id);
    if (any) {
        Form *n = form_new(f);
        Nib *was = nib_ref(*nib);
        change(id, *nib);
        /* a piece with two nodes has nothing in it, but for what they pull */
        form_drop(n, gone);
        nodes[id].n = 0;
        put(id, nib, was, n);
        nib_free(was);
    }
    mem_free(gone);
}

bool nib_plane_takes(int id, Nib **nib, bool takes, PlaneChange change)
{
    if (!nodes[id].n) return false;
    Form *n = form_new((*nib)->form);
    for (int i = 0; i < n->loops; i++) {
        bool on = false;
        for (int k = 0; k < n->loop[i].n; k++) on |= is_on(id, n->node[n->loop[i].first + k].id);
        if (on) piece_set(n, i, !takes);
    }
    change(id, *nib);
    Nib *now = nib_curved(n, *nib);
    nib_free(*nib);
    *nib = now;
    eye[id].of = now;
    ui_dirty_all();
    return true;
}

/* ---- a new piece ---- */

/* That path, in the plane, and where it is seen in a mirror. */
static void add(int id, Nib **nib, const Nib *from, const Path *p, bool takes, bool choose)
{
    Form *n = form_new(from->form);
    int before = n->loops;
    for (int k = 0; k < 4; k++) {
        if (k & ~plane_look.mirror) continue;
        int first = n->loops;
        form_take(n, p, k & NIB_SIDES ? -1 : 1, k & NIB_ENDS ? -1 : 1, 0, 0);
        for (int i = first; i < n->loops; i++) piece_set(n, i, !takes);
    }
    if (choose) nodes[id].n = 0;
    for (int i = before; i < n->loops && choose; i++) for (int k = 0; k < n->loop[i].n; k++) vec_push(&nodes[id], n->node[n->loop[i].first + k].id);
    put(id, nib, from, n);
}

static void figure(const Plane *p, int id, Nib **nib)
{
    double x0 = held.x, y0 = held.y, dx = back_x(p, in.x) - x0, dy = back_y(p, in.y) - y0;
    if (in.shift) { double k = fmax(fabs(dx), fabs(dy)); dx = dx < 0 ? -k : k; dy = dy < 0 ? -k : k; }
    double x1 = x0 + dx, y1 = y0 + dy;
    if (in.alt) { x0 -= dx; y0 -= dy; }
    if (fabs(x1 - x0) * p->s < 2 || fabs(y1 - y0) * p->s < 2) { nib_free(*nib); *nib = nib_ref(held.from); eye[id].of = *nib; ui_dirty_all(); return; }
    Path way = { .keep = true };
    path_reset(&way, .01f);
    float a = (float)fmin(x0, x1), b = (float)fmin(y0, y1), c = (float)fmax(x0, x1), d = (float)fmax(y0, y1), rx = (c - a) / 2, ry = (d - b) / 2;
    if (plane_look.tool == PLANE_BOX) { path_move(&way, a, b); path_line(&way, c, b); path_line(&way, c, d); path_line(&way, a, d); }
    else { path_move(&way, a, b + ry); path_arc(&way, rx, ry, 0, false, true, c, b + ry); path_arc(&way, rx, ry, 0, false, true, a, b + ry); }
    path_close(&way);
    add(id, nib, held.from, &way, held.takes, true);
    path_free(&way);
}

/* What the hand went around, with few nodes. */
static void by_hand(const Plane *p, int id, Nib **nib)
{
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < line.n; i++) { x0 = fmin2(x0, line.v[i].x); y0 = fmin2(y0, line.v[i].y); x1 = fmax2(x1, line.v[i].x); y1 = fmax2(y1, line.v[i].y); }
    if (line.n >= 3 && x1 - x0 > dp(3) && y1 - y0 > dp(3)) {
        Path q = { .keep = true }, way = { .keep = true };
        path_reset(&q, .5f);
        path_reset(&way, .01f);
        trace_loop(line.v, line.n, dp(2), &q);
        for (int i = 0; i < q.piece.n; i++) {
            PathPiece s = q.piece.v[i];
            for (int k = 0; k < 3; k++) { s.p[k].x = (float)back_x(p, s.p[k].x); s.p[k].y = (float)back_y(p, s.p[k].y); }
            vec_push(&way.piece, s);
        }
        add(id, nib, held.from, &way, held.takes, true);
        path_free(&q);
        path_free(&way);
    }
    line.n = 0;
}

static void end_lines(int id, Nib **nib, PlaneChange change)
{
    if (line.n >= 3) {
        Path way = { .keep = true };
        path_reset(&way, .01f);
        for (int i = 0; i < line.n; i++) if (i) path_line(&way, line.v[i].x, line.v[i].y); else path_move(&way, line.v[i].x, line.v[i].y);
        path_close(&way);
        Nib *was = nib_ref(*nib);
        change(id, *nib);
        add(id, nib, was, &way, line_takes, true);
        nib_free(was);
        path_free(&way);
    }
    line.n = 0;
    line_of = -1;
    ui_dirty_all();
}

/* Where the next corner would go: with Shift, straight or halfway from the last one. */
static Pt next_corner(const Plane *p)
{
    Pt q = { (float)back_x(p, in.x), (float)back_y(p, in.y) };
    if (!in.shift || !line.n) return q;
    Pt a = line.v[line.n - 1];
    float dx = q.x - a.x, dy = q.y - a.y, l = hypotf(dx, dy), t = floorf(atan2f(dy, dx) / (IRO_PI / 4) + .5f) * IRO_PI / 4;
    return (Pt){ a.x + cosf(t) * l, a.y + sinf(t) * l };
}

static bool at_first(const Plane *p) { return line.n >= 3 && hypotf(px(p, line.v[0].x) - in.x, py(p, line.v[0].y) - in.y) < dp(8); }

/* ---- the mouse ---- */

static void take_nodes(const Plane *p, int id, Nib **nib, bool twice, PlaneChange change)
{
    const Form *f = (*nib)->form;
    int part = NODE_AT, i = under(p, id, f, &part), before, piece;
    double t;
    if (i >= 0 && part == NODE_AT) {
        u32 node = f->node[i].id;
        if (twice || in.alt) {
            Form *n = form_new(f);
            Nib *was = nib_ref(*nib);
            form_set_smooth(n, i, !form_smooth(f, i));
            nodes[id].n = 0;
            vec_push(&nodes[id], node);
            change(id, *nib);
            put(id, nib, was, n);
            nib_free(was);
            return;
        }
        if (in.shift || in.ctrl) { turn(id, node); return; }
        if (!is_on(id, node)) { nodes[id].n = 0; vec_push(&nodes[id], node); }
        held.what = NODES;
    } else if (i >= 0) {
        held.what = PULL;
        held.part = part;
        held.node = f->node[i].id;
    } else if (f->nodes && form_closest(f, held.x, held.y, &before, &t) * p->s < dp(6) && twice && t > .001 && t < .999) {
        Form *n = form_new(f);
        Nib *was = nib_ref(*nib);
        int at = form_split(n, before, t);
        nodes[id].n = 0;
        vec_push(&nodes[id], n->node[at].id);
        change(id, *nib);
        put(id, nib, was, n);
        nib_free(was);
    } else if (f->nodes && (piece = piece_at(f, held.x, held.y)) >= 0 && !in.shift && !in.ctrl) {      /* all of a piece */
        nodes[id].n = 0;
        for (int k = 0; k < f->loop[piece].n; k++) vec_push(&nodes[id], f->node[f->loop[piece].first + k].id);
        held.what = NODES;
    } else {
        held.what = BOX;
        if (!in.shift && !in.ctrl) nodes[id].n = 0;
    }
}

static void drag_nodes(const Plane *p, int id, Nib **nib, PlaneChange change)
{
    double dx = back_x(p, in.x) - held.x, dy = back_y(p, in.y) - held.y;
    if (!held.moved && hypot(dx, dy) * p->s < dp(2)) return;
    if (!held.moved) change(id, held.from);
    held.moved = true;
    if (in.shift && held.what == NODES) { if (fabs(dx) > fabs(dy)) dy = 0; else dx = 0; }
    Form *n = form_new(held.from->form);
    for (int i = 0; i < n->nodes; i++) {
        const FormNode *w = &held.from->form->node[i];
        if (held.what == NODES && is_on(id, w->id)) form_drag(n, i, NODE_AT, w->p[NODE_AT][0] + dx, w->p[NODE_AT][1] + dy, false);
        if (held.what == PULL && w->id == held.node) form_drag(n, i, held.part, w->p[held.part][0] + dx, w->p[held.part][1] + dy, in.alt);
    }
    put(id, nib, held.from, n);
}

static void pressed(const Plane *p, u32 me, int id, Nib **nib, bool right, bool twice, PlaneChange change)
{
    ui_set_focus(me);
    if (right && plane_look.tool == PLANE_NODES) {
        int part, i = under(p, id, (*nib)->form, &part);
        if (i >= 0 && part == NODE_AT) { nodes[id].n = 0; vec_push(&nodes[id], (*nib)->form->node[i].id); nib_plane_drop(id, nib, change); }
        return;
    }
    if (plane_look.tool == PLANE_LINES) {
        if (line_of != id) line.n = 0;
        if ((right && line.n) || twice || at_first(p)) { end_lines(id, nib, change); return; }
        if (!line.n) line_takes = right || plane_look.takes;
        line_of = id;
        vec_push(&line, next_corner(p));
        return;
    }
    nib_free(held.from);
    memset(&held, 0, sizeof held);
    held.me = me;
    held.x = back_x(p, in.x);
    held.y = back_y(p, in.y);
    held.takes = right || plane_look.takes;
    held.from = nib_ref(*nib);
    if (right) ui_grab(me);
    if (plane_look.tool == PLANE_NODES) { take_nodes(p, id, nib, twice, change); return; }
    held.what = plane_look.tool == PLANE_FREE ? HAND : FIGURE;
    line.n = 0;
    if (held.what == HAND) vec_push(&line, ((Pt){ in.x, in.y }));
    change(id, *nib);
}

static void release(const Plane *p, int id, Nib **nib)
{
    if (held.what == HAND) by_hand(p, id, nib);
    if (held.what == BOX) {
        const Form *f = (*nib)->form;
        double x0 = fmin(held.x, back_x(p, in.x)), x1 = fmax(held.x, back_x(p, in.x)), y0 = fmin(held.y, back_y(p, in.y)), y1 = fmax(held.y, back_y(p, in.y));
        for (int i = 0; i < f->nodes; i++) {
            const double *q = f->node[i].p[NODE_AT];
            if (q[0] >= x0 && q[0] <= x1 && q[1] >= y0 && q[1] <= y1 && !is_on(id, f->node[i].id)) vec_push(&nodes[id], f->node[i].id);
        }
    }
    nib_free(held.from);
    memset(&held, 0, sizeof held);
    ui_dirty_all();
}

static void zoom(const Plane *p, int id, float by)
{
    double was = eye[id].zoom;
    eye[id].zoom = fmin(200, fmax(.1, was * by));
    double k = 1 - was / eye[id].zoom;
    eye[id].x += (in.x - (p->r.x0 + p->r.x1) / 2) / p->s * k;
    eye[id].y += (in.y - (p->r.y0 + p->r.y1) / 2) / p->s * k;
    ui_dirty_all();
}

static void keys(const Plane *p, int id, Nib **nib, PlaneChange change)
{
    static const struct { int vk, x, y; } arrows[] = { { VK_LEFT, -1, 0 }, { VK_RIGHT, 1, 0 }, { VK_UP, 0, -1 }, { VK_DOWN, 0, 1 } };
    if (line.n && line_of == id) {
        if (ui_key_hit(VK_RETURN)) { end_lines(id, nib, change); return; }
        if (ui_key_hit(VK_BACK)) { line.n--; ui_dirty_all(); return; }
        if (ui_key_hit(VK_ESCAPE)) { line.n = 0; line_of = -1; ui_dirty_all(); return; }
    }
    if (nodes[id].n && ui_key_hit(VK_ESCAPE)) { nodes[id].n = 0; ui_dirty_all(); }
    if (nodes[id].n && (ui_key_hit(VK_DELETE) || ui_key_hit(VK_BACK))) { nib_plane_drop(id, nib, change); return; }
    if (in.ctrl && ui_key_hit('A')) { nodes[id].n = 0; for (int i = 0; i < (*nib)->form->nodes; i++) vec_push(&nodes[id], (*nib)->form->node[i].id); plane_look.tool = PLANE_NODES; ui_dirty_all(); }
    for (int a = 0; a < COUNT(arrows) && nodes[id].n; a++) {
        if (!ui_key_hit(arrows[a].vk)) continue;
        double by = dp(in.shift ? 10 : 1) / p->s;
        Form *n = form_new((*nib)->form);
        Nib *was = nib_ref(*nib);
        for (int i = 0; i < n->nodes; i++) if (is_on(id, n->node[i].id)) form_drag(n, i, NODE_AT, n->node[i].p[NODE_AT][0] + arrows[a].x * by, n->node[i].p[NODE_AT][1] + arrows[a].y * by, false);
        change(id, *nib);
        put(id, nib, was, n);
        nib_free(was);
        return;
    }
}

/* ---- drawing ---- */

/* What it paints, where it is: the page is lighter than what is around it. */
static void picture(const Plane *p, int id, const Nib *n)
{
    int w = (int)rect_w(p->r), h = (int)rect_h(p->r);
    if (w < 1 || h < 1) return;
    float ox = p->x - p->r.x0, oy = p->y - p->r.y0;
    if (seen[id].of != n || seen[id].epoch != texture_epoch() || seen[id].back != theme.raised || seen[id].s != p->s || seen[id].x != ox || seen[id].y != oy || seen[id].w != w || seen[id].h != h) {
        u8 *in_ = mem_alloc((size_t)w * (size_t)h);
        u32 *px_ = mem_alloc((size_t)w * (size_t)h * sizeof *px_);
        pieces_mask(n->form, p->s, ox, oy, (Mask){ in_, w, h, w });
        double half = eye[id].half * p->s;
        int x0 = (int)(ox + eye[id].x * p->s - half), x1 = (int)(ox + eye[id].x * p->s + half), y0 = (int)(oy + eye[id].y * p->s - half), y1 = (int)(oy + eye[id].y * p->s + half);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            u32 back = x >= x0 && x < x1 && y >= y0 && y < y1 ? theme.raised : theme.pasteboard;
            u8 k = in_[y * w + x];
            float paints = 1;
            if (k && nib_field(n, (float)((((float)x + .5f - ox) / p->s - n->x0) / n->cell), (float)((((float)y + .5f - oy) / p->s - n->y0) / n->cell), NULL, &paints) <= 0) paints = 1;
            px_[y * w + x] = k ? color_mix(back, theme.text, (.2f + .55f * paints) * (float)k / 255) : back;
        }
        if (!seen[id].tex) seen[id].tex = texture_new();
        texture_set(seen[id].tex, w, h, 1, px_);
        mem_free(px_);
        mem_free(in_);
        seen[id].of = n;
        seen[id].rev++;
        seen[id].epoch = texture_epoch();
        seen[id].back = theme.raised;
        seen[id].s = p->s; seen[id].x = ox; seen[id].y = oy; seen[id].w = w; seen[id].h = h;
    }
    draw_image(p->r, (Rect){ 0, 0, 1, 1 }, seen[id].tex, seen[id].rev, true);
}

static void knob(float x, float y, float r, bool round, u32 color)
{
    draw_rect((Rect){ x - r - 1, y - r - 1, x + r + 1, y + r + 1 }, round ? r + 1 : dp(1), 0x90000000);
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, round ? r : dp(1), color);
}

static void outlines(const Plane *p, const Form *f)
{
    Path way = { 0 };
    path_reset(&way, .3f / p->s);
    form_outline(f, &way);
    for (int i = 0; i < way.sub.n; i++) {
        const Sub *s = &way.sub.v[i];
        u32 color = piece_adds(f, i) ? theme.text : theme.danger;
        for (int k = 0; k < s->n; k++) {
            Pt u = way.pt.v[s->first + k], v = way.pt.v[s->first + (k + 1) % s->n];
            draw_line(px(p, u.x), py(p, u.y), px(p, v.x), py(p, v.y), dp(1.2f), color);
        }
    }
    path_free(&way);
}

static void all_nodes(const Plane *p, int id, const Form *f, int hot, int part)
{
    for (int i = 0; i < f->nodes; i++) for (int k = 0; k < 3; k += 2) {
        const FormNode *n = &f->node[i];
        if (!is_on(id, n->id) || !pulls(n, k)) continue;
        float x = px(p, n->p[k][0]), y = py(p, n->p[k][1]);
        draw_line(px(p, n->p[NODE_AT][0]), py(p, n->p[NODE_AT][1]), x, y, dp(1), theme.accent);
        knob(x, y, dp(hot == i && part == k ? 4 : 3), true, theme.accent);
    }
    for (int i = 0; i < f->nodes; i++) {
        const FormNode *n = &f->node[i];
        float x = px(p, n->p[NODE_AT][0]), y = py(p, n->p[NODE_AT][1]);
        if (rect_has(rect_inset(p->r, -dp(6)), x, y)) knob(x, y, dp(hot == i && part == NODE_AT ? 4 : 3), form_smooth(f, i), is_on(id, n->id) ? theme.accent : 0xFFFFFFFF);
    }
}

void nib_plane(Rect r, u32 me, int id, Nib **nib, PlaneChange change)
{
    r = rect_round(r);
    if (eye[id].of != *nib) { if (held.what != PAN) look_at(id, *nib); eye[id].of = *nib; }
    tidy(id, (*nib)->form);
    if (plane_look.tool != PLANE_LINES && line_of == id) { line.n = 0; line_of = -1; }
    Plane p = plane_of(r, id);
    if (ui_over(r) && in.wheel != 0) { zoom(&p, id, powf(1.2f, in.wheel)); in.wheel = 0; p = plane_of(r, id); }
    Act a = ui_act(me, r);
    if (ui_over(r) && in.pressed[MOUSE_MIDDLE] && !held.what) {
        memset(&held, 0, sizeof held);
        held.what = PAN;
        held.me = me;
        held.mx = in.x;
        held.my = in.y;
        if (in.clicks == 2) { look_at(id, *nib); p = plane_of(r, id); }
        ui_grab(me);
    }
    if (held.what == PAN && held.me == me) {
        eye[id].x -= (in.x - held.mx) / p.s;
        eye[id].y -= (in.y - held.my) / p.s;
        held.mx = in.x;
        held.my = in.y;
        if (!in.down[MOUSE_MIDDLE]) held.what = NOTHING;
        p = plane_of(r, id);
        ui_dirty_all();
    } else {
        bool right = a.hot && in.pressed[MOUSE_RIGHT] && !ui_active();
        if (a.pressed || right) { pressed(&p, me, id, nib, right, a.twice, change); ui_dirty_all(); }
        else if (held.what && held.me == me) {
            if (held.what == NODES || held.what == PULL) drag_nodes(&p, id, nib, change);
            if (held.what == FIGURE) figure(&p, id, nib);
            if (held.what == HAND && (!line.n || hypotf(line.v[line.n - 1].x - in.x, line.v[line.n - 1].y - in.y) >= 1.5f)) vec_push(&line, ((Pt){ in.x, in.y }));
            ui_dirty_all();
        }
        if (held.what && held.me == me && !in.down[MOUSE_LEFT] && !in.down[MOUSE_RIGHT]) release(&p, id, nib);
        if (ui_focus() == me && !held.what) keys(&p, id, nib, change);
    }
    const Nib *n = *nib;
    clip_push(r);
    picture(&p, id, n);
    u32 faint = color_alpha(theme.accent, .5f);
    if (plane_look.mirror & NIB_SIDES) draw_rect((Rect){ floorf(p.x), r.y0, floorf(p.x) + 1, r.y1 }, 0, faint);
    if (plane_look.mirror & NIB_ENDS) draw_rect((Rect){ r.x0, floorf(p.y), r.x1, floorf(p.y) + 1 }, 0, faint);
    if (n->reach > 0) {                 /* where its centre is, and how far it goes: that is its size */
        float cx = px(&p, n->x0 + n->cx * n->cell), cy = py(&p, n->y0 + n->cy * n->cell), k = dp(4);
        draw_arc(cx, cy, (float)nib_wide(n) * p.s, dp(1), 0, 7, faint);
        draw_line(cx - k, cy, cx + k, cy, dp(1.5f), theme.accent);
        draw_line(cx, cy - k, cx, cy + k, dp(1.5f), theme.accent);
    }
    outlines(&p, n->form);
    bool on_nodes = plane_look.tool == PLANE_NODES;
    int part = NODE_AT, hot = on_nodes && a.hot && !held.what ? under(&p, id, n->form, &part) : -1;
    if (on_nodes) all_nodes(&p, id, n->form, hot, part);
    u32 pen = (held.what == HAND ? held.takes : line_takes) ? theme.danger : theme.accent;
    if (held.what == HAND && held.me == me) for (int i = 0; i < line.n; i++) {
        Pt u = line.v[i], v = line.v[(i + 1) % line.n];
        draw_line(u.x, u.y, v.x, v.y, dp(i + 1 < line.n ? 1.5f : .8f), pen);
    }
    if (line_of == id && line.n) {
        Pt q = at_first(&p) ? line.v[0] : next_corner(&p);
        for (int i = 0; i < line.n; i++) {
            Pt u = line.v[i], v = i + 1 < line.n ? line.v[i + 1] : q;
            if (i + 1 < line.n || a.hot) draw_line(px(&p, u.x), py(&p, u.y), px(&p, v.x), py(&p, v.y), dp(1.5f), pen);
        }
        for (int i = 0; i < line.n; i++) knob(px(&p, line.v[i].x), py(&p, line.v[i].y), dp(!i && at_first(&p) ? 5 : 3), false, pen);
    }
    if (held.what == BOX && held.me == me) draw_rect((Rect){ fmin2(px(&p, held.x), in.x), fmin2(py(&p, held.y), in.y), fmax2(px(&p, held.x), in.x), fmax2(py(&p, held.y), in.y) }, 0, color_alpha(theme.accent, .18f));
    clip_pop();
    if (held.what == PAN || (held.what == NODES && held.me == me)) ui_set_cursor(CURSOR_MOVE);
    else if (hot >= 0) ui_set_cursor(CURSOR_HAND);
    else if (a.hot) ui_set_cursor(on_nodes ? CURSOR_ARROW : CURSOR_CROSS);
}
