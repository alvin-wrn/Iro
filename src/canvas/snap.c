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

static bool nearest(const Canvas *c, bool vertical, double reach, int skip, double v, double *line)
{
    double best = reach;
    bool found = false;
    double fixed[3] = { 0, vertical ? c->w : c->h, (vertical ? c->w : c->h) / 2.0 };
#define TRY(at) do { double t = (at), d = fabs(v - t); if (d < best) { best = d; *line = t; found = true; } } while (0)
    if (assist.guides && assist.to_guides) for (int i = 0; i < c->guide.n; i++) if (i != skip && c->guide.v[i].vertical == vertical) TRY(c->guide.v[i].at);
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

void snap_point(const Canvas *c, double reach, float *x, float *y)
{
    double v[2] = { *x, *y }, line;
    hold = (SnapHold){ 0 };
    for (int k = 0; k < 2; k++)
        if (snap_value(c, k == 0, reach, -1, &v[k], &line)) { hold.on[k] = v[k] == line; hold.at[k] = line; }
    *x = (float)v[0];
    *y = (float)v[1];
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
}
