#include "canvas/snap.h"
#include "canvas/aims.h"
#include "canvas/assist.h"

static SnapHold hold;
static const SnapHold nothing = { .end = { .kind = END_KINDS } };

SnapHold snap_hold(void) { return hold; }
void snap_release(void) { hold = nothing; }
void snap_on(int guide) { hold = nothing; hold.free_[0] = guide + 1; }

double snap_pull(double d, double reach, double force)
{
    double a = fabs(d), stuck = reach * force;
    if (a >= reach) return d;
    if (a <= stuck) return 0;
    double out = reach * (a - stuck) / (reach - stuck);
    return d < 0 ? -out : out;
}

static int ignored = -1;
static u32 ignored_layer;
void snap_ignore(int guide) { ignored = guide; }
void snap_ignore_layer(u32 layer) { ignored_layer = layer; }

static double aspect(void) { return project_current() ? project_current()->aspect : 1; }

/* ---- what pulls ---- */

static Aims pulls;
static VEC(u32) movers;

/* Corners and sides pull as edges do, and everything else as the middle does. */
static bool wanted(const Canvas *c, const Aim *a)
{
    if (a->ref) {
        u32 l = a->end.kind == END_LAYER ? a->end.id : 0;
        if (l && ignored_layer && (l == ignored_layer || canvas_follows(c, l, ignored_layer))) return false;
        return a->group == 0 || a->group == 3 ? assist.to_edges : assist.to_middle;
    }
    for (int i = 0; i < movers.n; i++) if (movers.v[i] == a->end.id) return false;
    int g = ignored_layer ? canvas_find_guide(c, a->end.id) : -1;
    return g < 0 || !c->guide.v[g].layer || (c->guide.v[g].layer != ignored_layer && !canvas_follows(c, c->guide.v[g].layer, ignored_layer));
}

/* The one that is being moved, and those that are joined to it: they come along, and would hold it where it is. */
static void who_moves(const Canvas *c)
{
    movers.n = 0;
    if (ignored < 0 || ignored >= c->guide.n) return;
    vec_push(&movers, c->guide.v[ignored].id);
    for (int i = 0; i < movers.n; i++) for (int k = 0; k < c->relation.n; k++) {
        const Relation *r = &c->relation.v[k];
        if (r->kind != REL_JOIN || r->a.kind != END_GUIDE || r->b.kind != END_GUIDE || (r->a.id != movers.v[i] && r->b.id != movers.v[i])) continue;
        u32 other = r->a.id == movers.v[i] ? r->b.id : r->a.id;
        bool there = false;
        for (int q = 0; q < movers.n; q++) there |= movers.v[q] == other;
        if (!there) vec_push(&movers, other);
    }
}

static void gather(const Canvas *c)
{
    pulls.n = 0;
    if (!assist.snap) return;
    who_moves(c);
    const Aims *all = aims_of(c, aspect(), assist.to_guides, assist.to_edges || assist.to_middle);
    for (int i = 0; i < all->n; i++) if (wanted(c, &all->v[i])) vec_push(&pulls, all->v[i]);
}

/* ---- lines straight up or across ---- */

static bool nearest(const Canvas *c, bool vertical, double reach, int skip, double v, double *line, End *what)
{
    double best = reach, at;
    bool found = false;
    u32 no = skip >= 0 && skip < c->guide.n ? c->guide.v[skip].id : 0;
    *what = nothing.end;
#define TRY(t, e) do { double t_ = (t), d_ = fabs(v - t_); if (d_ < best) { best = d_; *line = t_; *what = (e); found = true; } } while (0)
    for (int i = 0; i < pulls.n; i++) {
        const Aim *a = &pulls.v[i];
        if (!a->line || (no && !a->ref && a->end.id == no)) continue;
        if (a->g.shape == GUIDE_ARC) TRY(vertical ? a->g.x : a->g.y, nothing.end);         /* its middle */
        else if (guide_axis(&a->g, &at) == (vertical ? 'x' : 'y')) TRY(at, a->end);
    }
    if (assist.grid && assist.to_grid) { double part = assist.grid_step / assist.grid_parts; TRY(floor(v / part + .5) * part, nothing.end); }
#undef TRY
    return found;
}

bool snap_value(const Canvas *c, bool vertical, double reach, int skip, double *v, double *line)
{
    End what;
    if (!assist.snap) return false;
    gather(c);
    if (!nearest(c, vertical, reach, skip, *v, line, &what)) return false;
    *v = *line + snap_pull(*v - *line, reach, assist.force / 100);
    return true;
}

/* ---- everything else ---- */

static int nearest_point(double reach, double x, double y)
{
    int found = -1;
    for (int i = 0; i < pulls.n; i++) {
        const Aim *a = &pulls.v[i];
        double d = a->line ? reach : hypot((a->x - x) * aspect(), a->y - y);
        if (d < reach) { reach = d; found = i; }
    }
    return found;
}

/* The nearest line that is not straight up or across, or curve, and the place on it. */
static int nearest_free(double reach, double x, double y, double *px, double *py)
{
    int found = -1;
    for (int i = 0; i < pulls.n; i++) {
        double qx, qy, d;
        if (!pulls.v[i].line || guide_axis(&pulls.v[i].g, &d) || (d = guide_closest(&pulls.v[i].g, aspect(), x, y, &qx, &qy)) >= reach) continue;
        reach = d;
        found = i;
        *px = qx;
        *py = qy;
    }
    return found;
}

static void keep(const Canvas *c, int k, int which)
{
    const Aim *a = &pulls.v[which];
    hold.free_[k] = a->ref ? -1 : 1 + canvas_find_guide(c, a->end.id);
    if (a->ref) hold.line[k] = a->g;
}

/* Where that one meets something else that also reaches the point: a line that
   already holds it, or another one. */
static bool crossing(const Canvas *c, int which, double reach, double x, double y, double *px, double *py)
{
    double best = reach * 1.5;
    bool found = false;
    Guide with[2] = { guide_line(hold.at[0], 0, 90), guide_line(0, hold.at[1], 0) };
    bool lines[2] = { hold.on[0], hold.on[1] };
    hold.on[0] = hold.on[1] = false;
    for (int i = -2; i < pulls.n; i++) {
        const Guide *g = i < 0 ? &with[i + 2] : &pulls.v[i].g;
        double qx, qy;
        if (i < 0 ? !lines[i + 2] : i == which || !pulls.v[i].line || guide_axis(g, &qx)) continue;
        if (guide_closest(g, aspect(), x, y, &qx, &qy) >= reach || !guide_cross(&pulls.v[which].g, g, aspect(), *px, *py, &qx, &qy)) continue;
        double d = hypot((qx - x) * aspect(), qy - y);
        if (d >= best) continue;
        best = d;
        found = true;
        hold.on[0] = i == -2;
        hold.on[1] = i == -1;
        hold.free_[1] = 0;
        if (i >= 0) keep(c, 1, i);
        *px = qx;
        *py = qy;
    }
    return found;
}

/* Pulls from (x, y) to that place, in a straight line. True when it is there. */
static bool pull_to(double range, double px, double py, double *x, double *y)
{
    double d = hypot((*x - px) * aspect(), *y - py), k = d > 0 ? snap_pull(d, range, assist.force / 100) / d : 0;
    *x = px + (*x - px) * k;
    *y = py + (*y - py) * k;
    return !k;
}

static void on_point(int which)
{
    hold = nothing;
    hold.point = true;
    hold.x = pulls.v[which].x;
    hold.y = pulls.v[which].y;
    hold.end = pulls.v[which].end;
}

void snap_point(const Canvas *c, double reach, float *x, float *y)
{
    double v[2] = { *x, *y }, line, near_ = reach, qx, qy, x_ = *x, y_ = *y;
    End ends[2] = { nothing.end, nothing.end }, what;
    hold = nothing;
    gather(c);
    int p = nearest_point(reach, x_, y_);
    if (p >= 0) {
        if (pull_to(reach, pulls.v[p].x, pulls.v[p].y, &x_, &y_)) on_point(p);
        *x = (float)x_;
        *y = (float)y_;
        return;
    }
    for (int k = 0; k < 2 && assist.snap; k++) {
        if (!nearest(c, k == 0, reach, -1, v[k], &line, &what)) continue;
        near_ = fmin(near_, fabs(v[k] - line));
        hold.on[k] = true;
        hold.at[k] = line;
        ends[k] = what;
        v[k] = line + snap_pull(v[k] - line, reach, assist.force / 100);
    }
    int f = nearest_free(reach, x_, y_, &qx, &qy);
    if (f >= 0) {
        SnapHold straight = hold;
        double d = hypot((qx - x_) * aspect(), qy - y_);
        bool both = crossing(c, f, reach, x_, y_, &qx, &qy);
        if (both || d <= near_) {
            keep(c, 0, f);
            if (pull_to(both ? reach * 1.5 : reach, qx, qy, &x_, &y_) && !both) hold.end = pulls.v[f].end;
            *x = (float)x_;
            *y = (float)y_;
            return;
        }
        hold = straight;
    }
    for (int k = 0; k < 2; k++) hold.on[k] &= v[k] == hold.at[k];
    if (hold.on[0] != hold.on[1]) hold.end = ends[hold.on[0] ? 0 : 1];
    *x = (float)v[0];
    *y = (float)v[1];
}

/* ---- several at once ---- */

/* Any of them to a point. */
static bool points_to_point(double reach, const double (*pt)[2], int n, double *dx, double *dy)
{
    double best = reach;
    int which = -1, from = 0;
    for (int i = 0; i < n; i++) {
        double x = pt[i][0] + *dx, y = pt[i][1] + *dy;
        int p = nearest_point(best, x, y);
        if (p < 0) continue;
        best = hypot((pulls.v[p].x - x) * aspect(), pulls.v[p].y - y);
        which = p;
        from = i;
    }
    if (which < 0) return false;
    double x = pt[from][0] + *dx, y = pt[from][1] + *dy;
    if (pull_to(reach, pulls.v[which].x, pulls.v[which].y, &x, &y)) on_point(which);
    *dx = x - pt[from][0];
    *dy = y - pt[from][1];
    return true;
}

/* To a line that is not straight. When a straight one holds it already, only along that one. */
static void points_to_free(const Canvas *c, double reach, const double (*pt)[2], int n, double *dx, double *dy)
{
    double best = reach, qx = 0, qy = 0, bx = 0, by = 0;
    int which = -1;
    bool along = hold.on[0] || hold.on[1];
    for (int i = 0; i < n; i++) {
        double x = pt[i][0] + *dx, y = pt[i][1] + *dy, px, py;
        int f = nearest_free(best, x, y, &px, &py);
        if (f < 0) continue;
        Guide line = guide_line(x, y, hold.on[0] ? 90 : 0);
        if (along && !guide_cross(&line, &pulls.v[f].g, aspect(), x, y, &px, &py)) continue;
        double d = hypot((px - x) * aspect(), py - y);
        if (d >= best) continue;
        which = f;
        best = d;
        qx = px; qy = py;
        bx = x; by = y;
    }
    if (which < 0) return;
    double x = bx, y = by;
    pull_to(reach, qx, qy, &x, &y);
    if (!hold.on[0]) *dx += x - bx;
    if (!hold.on[1]) *dy += y - by;
    keep(c, 0, which);
}

void snap_points(const Canvas *c, double reach, const double (*pt)[2], int n, double *dx, double *dy)
{
    double *move[2] = { dx, dy };
    hold = nothing;
    if (!assist.snap) return;
    gather(c);
    if (points_to_point(reach, pt, n, dx, dy)) return;
    for (int k = 0; k < 2; k++) {
        double best = reach, line, d = 0;
        End what;
        for (int i = 0; i < n; i++) {
            double v = pt[i][k] + *move[k];
            if (nearest(c, k == 0, best, -1, v, &line, &what)) { best = fabs(v - line); d = v - line; hold.on[k] = true; hold.at[k] = line; }
        }
        if (!hold.on[k]) continue;
        double to = snap_pull(d, reach, assist.force / 100);
        *move[k] += to - d;
        hold.on[k] = to == 0;
    }
    if (!hold.on[0] || !hold.on[1]) points_to_free(c, reach, pt, n, dx, dy);
}

void snap_box(const Canvas *c, double reach, const int box[4], double *dx, double *dy)
{
    double pt[9][2];
    for (int i = 0; i < 9; i++) { pt[i][0] = box[0] + (box[2] - box[0]) * (i % 3) / 2.; pt[i][1] = box[1] + (box[3] - box[1]) * (i / 3) / 2.; }
    snap_points(c, reach, (const double (*)[2])pt, 9, dx, dy);
}
