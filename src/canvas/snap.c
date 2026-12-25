#include "canvas/snap.h"
#include "canvas/assist.h"

static SnapHold hold;

SnapHold snap_hold(void) { return hold; }
void snap_release(void) { hold = (SnapHold){ 0 }; }

double snap_pull(double d, double reach, double force)
{
    double a = fabs(d), stuck = reach * force;
    if (a >= reach) return d;
    if (a <= stuck) return 0;
    double out = reach * (a - stuck) / (reach - stuck);
    return d < 0 ? -out : out;
}

static int ignored = -1;
void snap_ignore(int guide) { ignored = guide; }

static bool nearest(const Canvas *c, bool vertical, double reach, int skip, double v, double *line)
{
    double best = reach;
    bool found = false;
    double fixed[3] = { 0, vertical ? c->w : c->h, (vertical ? c->w : c->h) / 2.0 };
#define TRY(at) do { double t = (at), d = fabs(v - t); if (d < best) { best = d; *line = t; found = true; } } while (0)
    if (assist.guides && assist.to_guides)
        for (int i = 0; i < c->guide.n; i++) {
            const Guide *g = &c->guide.v[i];
            double at;
            char axis = guide_axis(g, &at);
            if (i == skip || i == ignored || guide_unseen(g)) continue;
            if (g->shape == GUIDE_ARC) TRY(vertical ? g->x : g->y);         /* its middle */
            else if (axis == (vertical ? 'x' : 'y')) TRY(at);
        }
    if (assist.grid && assist.to_grid) { double part = assist.grid_step / assist.grid_parts; TRY(floor(v / part + .5) * part); }
    if (assist.to_edges) { TRY(fixed[0]); TRY(fixed[1]); }
    if (assist.to_middle) TRY(fixed[2]);
#undef TRY
    return found;
}

bool snap_value(const Canvas *c, bool vertical, double reach, int skip, double *v, double *line)
{
    if (!assist.snap || !nearest(c, vertical, reach, skip, *v, line)) return false;
    *v = *line + snap_pull(*v - *line, reach, assist.force / 100);
    return true;
}

/* ---- guides that are not straight ---- */

static double aspect(void) { return project_current() ? project_current()->aspect : 1; }

/* The nearest to a point, and the place on it. */
static int nearest_free(const Canvas *c, double reach, double x, double y, double *px, double *py)
{
    int found = -1;
    if (!assist.snap || !assist.guides || !assist.to_guides) return -1;
    for (int i = 0; i < c->guide.n; i++) {
        double qx, qy, d;
        if (i == ignored || guide_unseen(&c->guide.v[i]) || guide_axis(&c->guide.v[i], &d) || (d = guide_closest(&c->guide.v[i], aspect(), x, y, &qx, &qy)) >= reach) continue;
        reach = d;
        found = i;
        *px = qx;
        *py = qy;
    }
    return found;
}

/* Where that guide meets something else that also reaches the point: a line that
   already holds it, or another guide. */
static bool crossing(const Canvas *c, int which, double reach, double x, double y, double *px, double *py)
{
    double best = reach * 1.5;
    bool found = false;
    Guide with[2] = { guide_line(hold.at[0], 0, 90), guide_line(0, hold.at[1], 0) };
    bool lines[2] = { hold.on[0], hold.on[1] };
    hold.on[0] = hold.on[1] = false;
    for (int i = -2; i < c->guide.n; i++) {
        const Guide *g = i < 0 ? &with[i + 2] : &c->guide.v[i];
        double qx, qy;
        if (i < 0 ? !lines[i + 2] : i == which || i == ignored || guide_unseen(g) || guide_axis(g, &qx)) continue;
        if (guide_closest(g, aspect(), x, y, &qx, &qy) >= reach || !guide_cross(&c->guide.v[which], g, aspect(), *px, *py, &qx, &qy)) continue;
        double d = hypot((qx - x) * aspect(), qy - y);
        if (d >= best) continue;
        best = d;
        found = true;
        hold.on[0] = i == -2;
        hold.on[1] = i == -1;
        hold.free_[1] = i < 0 ? 0 : i + 1;
        *px = qx;
        *py = qy;
    }
    return found;
}

/* Pulls from (x, y) to that place, in a straight line. */
static void pull_to(double range, double px, double py, double *x, double *y)
{
    double d = hypot((*x - px) * aspect(), *y - py), k = d > 0 ? snap_pull(d, range, assist.force / 100) / d : 0;
    *x = px + (*x - px) * k;
    *y = py + (*y - py) * k;
}

void snap_point(const Canvas *c, double reach, float *x, float *y)
{
    double v[2] = { *x, *y }, line, near_ = reach, qx, qy;
    hold = (SnapHold){ 0 };
    for (int k = 0; k < 2; k++) {
        double to = v[k];
        if (!snap_value(c, k == 0, reach, -1, &to, &line)) continue;
        near_ = fmin(near_, fabs(v[k] - line));
        hold.on[k] = true;
        hold.at[k] = line;
        v[k] = to;
    }
    int f = nearest_free(c, reach, *x, *y, &qx, &qy);
    if (f >= 0) {
        SnapHold straight = hold;
        double x_ = *x, y_ = *y, d = hypot((qx - x_) * aspect(), qy - y_);
        bool both = crossing(c, f, reach, x_, y_, &qx, &qy);
        if (both || d <= near_) {
            hold.free_[0] = f + 1;
            pull_to(both ? reach * 1.5 : reach, qx, qy, &x_, &y_);
            *x = (float)x_;
            *y = (float)y_;
            return;
        }
        hold = straight;
    }
    for (int k = 0; k < 2; k++) hold.on[k] &= v[k] == hold.at[k];
    *x = (float)v[0];
    *y = (float)v[1];
}

/* A corner or the middle of a box. When a straight line holds it already, only
   along that line. */
static void box_to_free(const Canvas *c, double reach, const int box[4], double *dx, double *dy)
{
    double best = reach, qx = 0, qy = 0, bx = 0, by = 0;
    int which = -1;
    bool along = hold.on[0] || hold.on[1];
    for (int i = 0; i < 5; i++) {
        double x = (i == 4 ? (box[0] + box[2]) / 2.0 : box[i & 1 ? 2 : 0]) + *dx, y = (i == 4 ? (box[1] + box[3]) / 2.0 : box[i & 2 ? 3 : 1]) + *dy, px, py;
        int f = nearest_free(c, best, x, y, &px, &py);
        if (f < 0) continue;
        Guide line = guide_line(x, y, hold.on[0] ? 90 : 0);
        if (along && !guide_cross(&line, &c->guide.v[f], aspect(), x, y, &px, &py)) continue;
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
    hold.free_[0] = which + 1;
}
void snap_box(const Canvas *c, double reach, const int box[4], double *dx, double *dy)
{
    double *move[2] = { dx, dy };
    hold = (SnapHold){ 0 };
    for (int k = 0; k < 2 && assist.snap; k++) {
        double sides[3] = { box[k], box[k + 2], (box[k] + box[k + 2]) / 2.0 }, best = reach, at = 0, line;
        for (int i = 0; i < 3; i++) {
            double v = sides[i] + *move[k];
            if (nearest(c, k == 0, best, -1, v, &line)) { best = fabs(v - line); at = line; hold.on[k] = true; hold.at[k] = line; }
        }
        if (!hold.on[k]) continue;
        /* which side it was matters no more: all move the same */
        double d = 0;
        for (int i = 0; i < 3; i++) { double e = sides[i] + *move[k] - at; if (fabs(fabs(e) - best) < 1e-9) d = e; }
        double to = snap_pull(d, reach, assist.force / 100);
        *move[k] += to - d;
        hold.on[k] = to == 0;
    }
    if (!hold.on[0] || !hold.on[1]) box_to_free(c, reach, box, dx, dy);
}
