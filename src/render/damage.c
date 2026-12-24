/* The parts of the window to draw again, as a few rectangles that never overlap. */
#include "render/render.h"

static i64 area(IRect r) { return (i64)(r.x1 - r.x0) * (r.y1 - r.y0); }
static IRect join(IRect a, IRect b)
{
    return (IRect){ imin(a.x0, b.x0), imin(a.y0, b.y0), imax(a.x1, b.x1), imax(a.y1, b.y1) };
}
static bool touch(IRect a, IRect b) { return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1; }

void damage_add(Damage *d, Rect f, int w, int h)
{
    IRect r = { imax(0, (int)floorf(f.x0)), imax(0, (int)floorf(f.y0)), imin(w, (int)ceilf(f.x1)), imin(h, (int)ceilf(f.y1)) };
    if (r.x0 >= r.x1 || r.y0 >= r.y1) return;
    /* join with whatever it touches, or when joining wastes little */
    for (int i = 0; i < d->n;) {
        IRect j = join(d->v[i], r);
        if (touch(d->v[i], r) || area(j) <= area(d->v[i]) + area(r) + 256) {
            r = j;
            d->v[i] = d->v[--d->n];
            i = 0;
        } else i++;
    }
    if (d->n < MAX_DAMAGE) { d->v[d->n++] = r; return; }
    /* full: join with the one that grows the least, and check again */
    int best = 0;
    i64 cost = INT64_MAX;
    for (int i = 0; i < d->n; i++) {
        i64 c = area(join(d->v[i], r)) - area(d->v[i]);
        if (c < cost) { cost = c; best = i; }
    }
    r = join(d->v[best], r);
    d->v[best] = d->v[--d->n];
    damage_add(d, (Rect){ (float)r.x0, (float)r.y0, (float)r.x1, (float)r.y1 }, w, h);
}
