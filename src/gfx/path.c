#include "gfx/path.h"

void path_reset(Path *p, float tol)
{
    p->pt.n = p->sub.n = p->piece.n = 0;
    p->tol = tol;
}

void path_free(Path *p)
{
    vec_free(&p->pt);
    vec_free(&p->sub);
    vec_free(&p->piece);
}

static void note(Path *p, char kind, Pt a, Pt b, Pt to) { if (p->keep) vec_push(&p->piece, ((PathPiece){ kind, { a, b, to } })); }

Pt path_at(const Path *p) { return p->pt.n ? p->pt.v[p->pt.n - 1] : (Pt){ 0, 0 }; }

void path_move(Path *p, float x, float y)
{
    note(p, 'M', (Pt){ x, y }, (Pt){ x, y }, (Pt){ x, y });
    vec_push(&p->sub, ((Sub){ p->pt.n, 1, false }));
    vec_push(&p->pt, ((Pt){ x, y }));
}

static void line(Path *p, float x, float y)
{
    if (!p->sub.n) { path_move(p, x, y); return; }
    Sub *s = &p->sub.v[p->sub.n - 1];
    if (s->closed) {            /* going on after Z starts where the last one began */
        Pt a = p->pt.v[s->first];
        path_move(p, a.x, a.y);
        s = &p->sub.v[p->sub.n - 1];
    }
    vec_push(&p->pt, ((Pt){ x, y }));
    s->n++;
}

/* Where the next piece begins: after Z, where the last one did. */
static Pt from(const Path *p)
{
    const Sub *s = p->sub.n ? &p->sub.v[p->sub.n - 1] : NULL;
    return s && s->closed ? p->pt.v[s->first] : path_at(p);
}

void path_line(Path *p, float x, float y)
{
    bool first = !p->sub.n;             /* then it is only a beginning */
    Pt to = { x, y };
    line(p, x, y);
    if (!first) note(p, 'L', to, to, to);
}

static int steps(const Path *p, float bend)
{
    float n = ceilf(sqrtf(bend / fmax2(p->tol, 1e-6f)));
    return iclamp((int)n, 1, 64);
}

void path_quad(Path *p, float cx, float cy, float x, float y)
{
    Pt a = from(p);
    int n = steps(p, hypotf(a.x - 2 * cx + x, a.y - 2 * cy + y) * .25f);
    for (int i = 1; i <= n; i++) {
        float t = (float)i / (float)n, u = 1 - t;
        line(p, u * u * a.x + 2 * u * t * cx + t * t * x, u * u * a.y + 2 * u * t * cy + t * t * y);
    }
    note(p, 'C', (Pt){ a.x + (cx - a.x) * 2 / 3, a.y + (cy - a.y) * 2 / 3 }, (Pt){ x + (cx - x) * 2 / 3, y + (cy - y) * 2 / 3 }, (Pt){ x, y });
}

void path_cubic(Path *p, float ax, float ay, float bx, float by, float x, float y)
{
    Pt o = from(p);
    float d1 = hypotf(o.x - 2 * ax + bx, o.y - 2 * ay + by), d2 = hypotf(ax - 2 * bx + x, ay - 2 * by + y);
    int n = steps(p, fmax2(d1, d2) * .75f);
    for (int i = 1; i <= n; i++) {
        float t = (float)i / (float)n, u = 1 - t;
        float k0 = u * u * u, k1 = 3 * u * u * t, k2 = 3 * u * t * t, k3 = t * t * t;
        line(p, k0 * o.x + k1 * ax + k2 * bx + k3 * x, k0 * o.y + k1 * ay + k2 * by + k3 * y);
    }
    note(p, 'C', (Pt){ ax, ay }, (Pt){ bx, by }, (Pt){ x, y });
}

/* From end points to centre, as in the appendix of the SVG specification. */
void path_arc(Path *p, float rx, float ry, float turn, bool large, bool sweep, float x, float y)
{
    Pt a = path_at(p);
    rx = fabsf(rx);
    ry = fabsf(ry);
    if (rx < 1e-6f || ry < 1e-6f) { path_line(p, x, y); return; }
    if (a.x == x && a.y == y) return;
    float c = cosf(turn), s = sinf(turn);
    float dx = (a.x - x) / 2, dy = (a.y - y) / 2;
    float px = c * dx + s * dy, py = -s * dx + c * dy;
    float big = px * px / (rx * rx) + py * py / (ry * ry);
    if (big > 1) { rx *= sqrtf(big); ry *= sqrtf(big); }
    float den = rx * rx * py * py + ry * ry * px * px;
    float k = sqrtf(fmax2(0, (rx * rx * ry * ry - den) / den)) * (large == sweep ? -1.f : 1.f);
    float qx = k * rx * py / ry, qy = -k * ry * px / rx;
    float mx = c * qx - s * qy + (a.x + x) / 2, my = s * qx + c * qy + (a.y + y) / 2;
    float t0 = atan2f((py - qy) / ry, (px - qx) / rx), t1 = atan2f((-py - qy) / ry, (-px - qx) / rx);
    float dt = t1 - t0;
    if (sweep && dt < 0) dt += 2 * IRO_PI;
    if (!sweep && dt > 0) dt -= 2 * IRO_PI;
    if (p->keep) {                      /* a curve for each quarter of a turn, or less */
        int q = imax(1, (int)ceilf(fabsf(dt) / (IRO_PI / 2) - 1e-3f));
        float h = 4.f / 3 * tanf(dt / (float)q / 4);
        for (int i = 0; i < q; i++) {
            float u = t0 + dt * (float)i / (float)q, v = t0 + dt * (float)(i + 1) / (float)q;
            float e[6] = { rx * (cosf(u) - h * sinf(u)), ry * (sinf(u) + h * cosf(u)), rx * (cosf(v) + h * sinf(v)), ry * (sinf(v) - h * cosf(v)), rx * cosf(v), ry * sinf(v) }, o[6];
            for (int j = 0; j < 6; j += 2) { o[j] = c * e[j] - s * e[j + 1] + mx; o[j + 1] = s * e[j] + c * e[j + 1] + my; }
            path_cubic(p, o[0], o[1], o[2], o[3], i + 1 < q ? o[4] : x, i + 1 < q ? o[5] : y);
        }
        return;
    }
    int n = imax(1, steps(p, fmax2(rx, ry) * dt * dt / 8));
    for (int i = 1; i < n; i++) {
        float t = t0 + dt * (float)i / (float)n;
        float ex = rx * cosf(t), ey = ry * sinf(t);
        path_line(p, c * ex - s * ey + mx, s * ex + c * ey + my);
    }
    path_line(p, x, y);
}

void path_close(Path *p)
{
    if (!p->sub.n) return;
    note(p, 'Z', path_at(p), path_at(p), path_at(p));
    p->sub.v[p->sub.n - 1].closed = true;
}

/* ---- the "d" attribute ---- */

static void gap(const char **s)
{
    while (**s && strchr(" ,\t\r\n", **s)) ++*s;
}

static bool number(const char **s, float *v)
{
    gap(s);
    const char *p = *s;
    double n = 0, f = 1;
    bool neg = *p == '-', any = false;
    if (*p == '-' || *p == '+') p++;
    for (; *p >= '0' && *p <= '9'; p++, any = true) n = n * 10 + (*p - '0');
    if (*p == '.') for (p++; *p >= '0' && *p <= '9'; p++, any = true) n += (*p - '0') * (f *= .1);
    if (!any) return false;
    if ((*p == 'e' || *p == 'E') && (p[1] == '-' || p[1] == '+' || (p[1] >= '0' && p[1] <= '9'))) {
        bool down = p[1] == '-';
        int e = 0;
        for (p += p[1] == '-' || p[1] == '+' ? 2 : 1; *p >= '0' && *p <= '9'; p++) e = imin(e * 10 + (*p - '0'), 99);
        n *= pow(10, down ? -e : e);
    }
    *v = (float)(neg ? -n : n);
    *s = p;
    return true;
}

/* Flags may come without anything between them: "a1 1 0 01.5.5" */
static bool flag(const char **s, float *v)
{
    gap(s);
    if (**s != '0' && **s != '1') return false;
    *v = (float)(*(*s)++ - '0');
    return true;
}

static int args_of(char c)
{
    switch (c | 32) {
    case 'm': case 'l': case 't': return 2;
    case 'h': case 'v': return 1;
    case 'c': return 6;
    case 's': case 'q': return 4;
    case 'a': return 7;
    case 'z': return 0;
    default: return -1;
    }
}

bool path_svg(Path *p, const char *d)
{
    char cmd = 0, prev = 0;
    Pt ctrl = { 0, 0 };
    for (;;) {
        gap(&d);
        if (!*d) return true;
        if ((*d | 32) >= 'a' && (*d | 32) <= 'z') cmd = *d++;
        else if (!cmd || (cmd | 32) == 'z') return false;
        int n = args_of(cmd);
        if (n < 0) return false;
        float a[7];
        for (int i = 0; i < n; i++) {
            bool is_flag = (cmd | 32) == 'a' && (i == 3 || i == 4);
            if (!(is_flag ? flag(&d, &a[i]) : number(&d, &a[i]))) return false;
        }
        Pt at = path_at(p);
        if (p->sub.n && p->sub.v[p->sub.n - 1].closed) at = p->pt.v[p->sub.v[p->sub.n - 1].first];
        bool rel = cmd >= 'a';
        char c = (char)(cmd | 32);
        if (rel && c != 'a' && c != 'h' && c != 'v')
            for (int i = 0; i < n; i++) a[i] += i & 1 ? at.y : at.x;
        if (c != 'm' && c != 'z' && p->sub.n && p->sub.v[p->sub.n - 1].closed) path_move(p, at.x, at.y);
        switch (c) {
        case 'm':
            path_move(p, a[0], a[1]);
            cmd = rel ? 'l' : 'L';
            break;
        case 'l': path_line(p, a[0], a[1]); break;
        case 'h': path_line(p, rel ? at.x + a[0] : a[0], at.y); break;
        case 'v': path_line(p, at.x, rel ? at.y + a[0] : a[0]); break;
        case 'c':
            path_cubic(p, a[0], a[1], a[2], a[3], a[4], a[5]);
            ctrl = (Pt){ a[2], a[3] };
            break;
        case 's': {
            Pt r = prev == 'c' || prev == 's' ? (Pt){ 2 * at.x - ctrl.x, 2 * at.y - ctrl.y } : at;
            path_cubic(p, r.x, r.y, a[0], a[1], a[2], a[3]);
            ctrl = (Pt){ a[0], a[1] };
            break;
        }
        case 'q':
            path_quad(p, a[0], a[1], a[2], a[3]);
            ctrl = (Pt){ a[0], a[1] };
            break;
        case 't':
            ctrl = prev == 'q' || prev == 't' ? (Pt){ 2 * at.x - ctrl.x, 2 * at.y - ctrl.y } : at;
            path_quad(p, ctrl.x, ctrl.y, a[0], a[1]);
            break;
        case 'a':
            path_arc(p, a[0], a[1], a[2] * IRO_PI / 180, a[3] != 0, a[4] != 0,
                     rel ? at.x + a[5] : a[5], rel ? at.y + a[6] : a[6]);
            break;
        case 'z': path_close(p); break;
        }
        prev = c;
    }
}
