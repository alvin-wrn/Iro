#include "gfx/widen.h"

#define MITER 4.f               /* as in SVG: a sharper corner is cut */

/* All of them turn the same way, so that where two are one over the other they do not cancel out. */
static void piece(Path *out, const Pt *q, int n)
{
    float area = 0;
    for (int i = 0; i < n; i++) { Pt a = q[i], b = q[(i + 1) % n]; area += (a.x - q[0].x) * (b.y - q[0].y) - (b.x - q[0].x) * (a.y - q[0].y); }
    if (area == 0) return;
    for (int i = 0; i < n; i++) {
        Pt a = q[area > 0 ? i : n - 1 - i];
        if (i) path_line(out, a.x, a.y); else path_move(out, a.x, a.y);
    }
    path_close(out);
}

/* From one side of c to the other, around it. */
static void fan(Path *out, Pt c, float from, float turn, float half, float tol)
{
    Pt q[66];
    int n = iclamp((int)ceilf(fabsf(turn) / (2 * acosf(1 - fclamp(tol / half, 1e-5f, .5f)))), 1, 64);
    q[0] = c;
    for (int i = 0; i <= n; i++) { float a = from + turn * (float)i / (float)n; q[i + 1] = (Pt){ c.x + cosf(a) * half, c.y + sinf(a) * half }; }
    piece(out, q, n + 2);
}

static void corner(Path *out, Pt c, Pt u, Pt v, float half, WidenJoin join, float tol)
{
    float cross = u.x * v.y - u.y * v.x, dot = u.x * v.x + u.y * v.y, side = cross > 0 ? -1.f : 1.f;
    if (fabsf(cross) < 1e-7f && dot > 0) return;
    Pt a = { -u.y * side * half, u.x * side * half }, b = { -v.y * side * half, v.x * side * half };      /* the outer side */
    if (join == TURN_ROUND) { fan(out, c, atan2f(a.y, a.x), atan2f(cross, dot), half, tol); return; }
    Pt q[4] = { c, { c.x + a.x, c.y + a.y }, { c.x + b.x, c.y + b.y } };
    int n = 3;
    float k = (1 + dot) / 2;            /* the square of the sine of half the angle inside */
    if (join == TURN_MITER && k * MITER * MITER >= 1) {
        q[3] = q[2];
        q[2] = (Pt){ c.x + (a.x + b.x) / (2 * k), c.y + (a.y + b.y) / (2 * k) };
        n = 4;
    }
    piece(out, q, n);
}

void path_widen(const Path *p, float width, WidenCap cap, WidenJoin join, float tol, Path *out)
{
    float half = width / 2;
    VEC(Pt) v = { 0 };
    if (!(half > 0)) return;
    for (int i = 0; i < p->sub.n; i++) {
        const Sub s = p->sub.v[i];
        const Pt *q = p->pt.v + s.first;
        v.n = 0;
        for (int k = 0; k < s.n; k++) if (!v.n || hypotf(q[k].x - v.v[v.n - 1].x, q[k].y - v.v[v.n - 1].y) > half * 1e-4f) vec_push(&v, q[k]);
        while (s.closed && v.n > 1 && hypotf(v.v[0].x - v.v[v.n - 1].x, v.v[0].y - v.v[v.n - 1].y) <= half * 1e-4f) v.n--;
        if (!v.n) continue;
        if (v.n == 1) {                 /* a dot */
            Pt c = v.v[0], sq[4] = { { c.x - half, c.y - half }, { c.x + half, c.y - half }, { c.x + half, c.y + half }, { c.x - half, c.y + half } };
            if (cap == END_ROUND) fan(out, c, 0, 2 * IRO_PI, half, tol); else if (cap == END_SQUARE) piece(out, sq, 4);
            continue;
        }
        bool closed = s.closed && v.n > 2;
        int sides = closed ? v.n : v.n - 1;
        Pt first = { 0, 0 }, was = { 0, 0 };
        for (int k = 0; k < sides; k++) {
            Pt a = v.v[k], b = v.v[(k + 1) % v.n];
            float l = hypotf(b.x - a.x, b.y - a.y);
            Pt d = { (b.x - a.x) / l, (b.y - a.y) / l }, o = { -d.y * half, d.x * half };
            float back = !closed && !k && cap == END_SQUARE ? half : 0, on = !closed && k == sides - 1 && cap == END_SQUARE ? half : 0;
            Pt e = { a.x - d.x * back, a.y - d.y * back }, f = { b.x + d.x * on, b.y + d.y * on };
            Pt r[4] = { { e.x + o.x, e.y + o.y }, { f.x + o.x, f.y + o.y }, { f.x - o.x, f.y - o.y }, { e.x - o.x, e.y - o.y } };
            piece(out, r, 4);
            if (k) corner(out, a, was, d, half, join, tol); else first = d;
            if (cap == END_ROUND && !closed) {
                float t = atan2f(d.y, d.x);
                if (!k) fan(out, a, t + IRO_PI / 2, IRO_PI, half, tol);
                if (k == sides - 1) fan(out, b, t - IRO_PI / 2, IRO_PI, half, tol);
            }
            was = d;
        }
        if (closed) corner(out, v.v[0], was, first, half, join, tol);
    }
    vec_free(&v);
}
