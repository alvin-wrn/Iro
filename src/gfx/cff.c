/* PostScript outlines: the "CFF " table of .otf fonts. */
#include "gfx/font_data.h"

/* ---- its containers ---- */

typedef struct { u32 at, end; } Span;

static u32 offset(const Font *f, u32 o, int size)
{
    u32 v = 0;
    for (int i = 0; i < size; i++) v = v << 8 | r8(f, o + (u32)i);
    return v;
}

static int index_count(const Font *f, u32 at) { return at ? (int)r16(f, at) : 0; }

static Span index_item(const Font *f, u32 at, int i)
{
    int n = index_count(f, at), size = (int)r8(f, at + 2);
    if (i < 0 || i >= n || size < 1 || size > 4) return (Span){ 0, 0 };
    u32 table = at + 3, data = table + (u32)(n + 1) * (u32)size - 1;
    Span s = { data + offset(f, table + (u32)(i * size), size), data + offset(f, table + (u32)((i + 1) * size), size) };
    return s.end > f->n || s.at > s.end ? (Span){ 0, 0 } : s;
}

static u32 index_end(const Font *f, u32 at)
{
    int n = index_count(f, at), size = (int)r8(f, at + 2);
    if (!n) return at + 2;
    u32 table = at + 3;
    return table + (u32)(n + 1) * (u32)size - 1 + offset(f, table + (u32)(n * size), size);
}

/* The numbers before that operator (12 and another one: 0x0C00 | it). */
static int dict(const Font *f, Span s, int want, double *out, int most)
{
    double v[48];
    int n = 0;
    for (u32 p = s.at; p < s.end;) {
        int b = (int)r8(f, p++);
        double x = 0;
        if (b <= 21) {
            if (b == 12) b = 0x0C00 | (int)r8(f, p++);
            if (b == want) {
                for (int i = 0; i < n && i < most; i++) out[i] = v[i];
                return n;
            }
            n = 0;
            continue;
        }
        if (b == 28) { x = s16(f, p); p += 2; }
        else if (b == 29) { x = (double)(i32)r32(f, p); p += 4; }
        else if (b == 30) { while (p < s.end && (r8(f, p) & 15) != 15 && r8(f, p) >> 4 != 15) p++; p++; }     /* none of what is asked is a fraction */
        else if (b >= 32 && b <= 246) x = b - 139;
        else if (b >= 247 && b <= 250) x = (b - 247) * 256 + (int)r8(f, p++) + 108;
        else if (b >= 251 && b <= 254) x = -(b - 251) * 256 - (int)r8(f, p++) - 108;
        if (n < COUNT(v)) v[n++] = x;
    }
    return 0;
}

static u32 where(const Font *f, Span s, int op)
{
    double v[2];
    return dict(f, s, op, v, 2) >= 1 && v[0] > 0 && v[0] < (double)f->n ? f->cff + (u32)v[0] : 0;
}

/* The routines of the font described there. */
static u32 routines(const Font *f, Span s)
{
    double v[2], o;
    if (dict(f, s, 18, v, 2) < 2 || v[0] < 0 || v[1] < 0 || v[0] + v[1] > (double)f->n) return 0;
    Span private_ = { f->cff + (u32)v[1], f->cff + (u32)v[1] + (u32)v[0] };
    return dict(f, private_, 19, &o, 1) >= 1 && o > 0 && o < (double)f->n ? private_.at + (u32)o : 0;
}

bool cff_open(Font *f)
{
    u32 names = f->cff + r8(f, f->cff + 2), tops = index_end(f, names), strings = index_end(f, tops);
    Span top = index_item(f, tops, 0);
    if (r8(f, f->cff) != 1 || !top.at) return false;
    f->gsubrs = index_end(f, strings);
    f->chars = where(f, top, 17);
    f->fd_array = where(f, top, 0x0C24);
    f->fd_select = where(f, top, 0x0C25);
    f->subrs = f->fd_array ? 0 : routines(f, top);
    return index_count(f, f->chars) > 0;
}

/* ---- the program of each letter ---- */

typedef struct {
    const Font *f;
    Path *out;
    double v[64], x, y;
    int n, stems, left;         /* left: steps it may still take */
    u32 subrs;
    bool open, over;
} Run;

static void move(Run *r, double dx, double dy)
{
    if (r->open) path_close(r->out);
    r->open = true;
    path_move(r->out, (float)(r->x += dx), (float)(r->y += dy));
}

static void line(Run *r, double dx, double dy) { path_line(r->out, (float)(r->x += dx), (float)(r->y += dy)); }

static void curve(Run *r, double ax, double ay, double bx, double by, double cx, double cy)
{
    ax += r->x; ay += r->y;
    bx += ax; by += ay;
    r->x = bx + cx;
    r->y = by + cy;
    path_cubic(r->out, (float)ax, (float)ay, (float)bx, (float)by, (float)r->x, (float)r->y);
}

static void turns(Run *r, bool flat)           /* hvcurveto and vhcurveto */
{
    const double *v = r->v;
    for (int i = 0; i + 4 <= r->n; i += 4, flat = !flat) {
        double last = r->n - i == 5 ? v[i + 4] : 0;
        if (flat) curve(r, v[i], 0, v[i + 1], v[i + 2], last, v[i + 3]);
        else curve(r, 0, v[i], v[i + 1], v[i + 2], v[i + 3], last);
    }
}

static void flex(Run *r, int op)
{
    const double *v = r->v;
    double x = r->x, y = r->y;
    if (op == 34 && r->n >= 7) {
        curve(r, v[0], 0, v[1], v[2], v[3], 0);
        curve(r, v[4], 0, v[5], -v[2], v[6], 0);
    } else if (op == 35 && r->n >= 12) {
        curve(r, v[0], v[1], v[2], v[3], v[4], v[5]);
        curve(r, v[6], v[7], v[8], v[9], v[10], v[11]);
    } else if (op == 36 && r->n >= 9) {
        curve(r, v[0], v[1], v[2], v[3], v[4], 0);
        curve(r, v[5], 0, v[6], v[7], v[8], y - (r->y + v[7]));
    } else if (op == 37 && r->n >= 11) {
        double dx = v[0] + v[2] + v[4] + v[6] + v[8], dy = v[1] + v[3] + v[5] + v[7] + v[9];
        curve(r, v[0], v[1], v[2], v[3], v[4], v[5]);
        bool flat = fabs(dx) > fabs(dy);
        double bx = r->x + v[6] + v[8], by = r->y + v[7] + v[9];
        curve(r, v[6], v[7], v[8], v[9], flat ? v[10] : x - bx, flat ? y - by : v[10]);
    }
}

static void run(Run *r, Span s, int depth);

static void call(Run *r, u32 list, int depth)
{
    int n = index_count(r->f, list), bias = n < 1240 ? 107 : n < 33900 ? 1131 : 32768;
    if (r->n < 1 || depth > 10) { r->over = true; return; }
    Span s = index_item(r->f, list, (int)r->v[--r->n] + bias);
    if (s.at) run(r, s, depth + 1); else r->over = true;
}

static void run(Run *r, Span s, int depth)
{
    const Font *f = r->f;
    double *v = r->v;
    for (u32 p = s.at; p < s.end && !r->over;) {
        int b = (int)r8(f, p++), i = 0, n = r->n;
        if (--r->left < 0) { r->over = true; return; }
        if (b == 28 || b >= 32) {
            double x;
            if (b == 28) { x = s16(f, p); p += 2; }
            else if (b <= 246) x = b - 139;
            else if (b <= 250) x = (b - 247) * 256 + (int)r8(f, p++) + 108;
            else if (b <= 254) x = -(b - 251) * 256 - (int)r8(f, p++) - 108;
            else { x = (double)(i32)r32(f, p) / 65536; p += 4; }
            if (n < COUNT(r->v)) v[r->n++] = x;
            continue;
        }
        switch (b) {
        case 1: case 3: case 18: case 23: r->stems += n / 2; break;
        case 19: case 20: r->stems += n / 2; p += (u32)(r->stems + 7) / 8; break;
        /* the width of the letter may come before what is asked, so the last ones count */
        case 21: if (n >= 2) move(r, v[n - 2], v[n - 1]); break;
        case 22: if (n >= 1) move(r, v[n - 1], 0); break;
        case 4: if (n >= 1) move(r, 0, v[n - 1]); break;
        case 5: for (; i + 2 <= n; i += 2) line(r, v[i], v[i + 1]); break;
        case 6: case 7: for (; i < n; i++) if ((b == 6) == !(i & 1)) line(r, v[i], 0); else line(r, 0, v[i]); break;
        case 8: for (; i + 6 <= n; i += 6) curve(r, v[i], v[i + 1], v[i + 2], v[i + 3], v[i + 4], v[i + 5]); break;
        case 24:
            for (; i + 8 <= n; i += 6) curve(r, v[i], v[i + 1], v[i + 2], v[i + 3], v[i + 4], v[i + 5]);
            if (i + 2 <= n) line(r, v[i], v[i + 1]);
            break;
        case 25:
            for (; i + 8 <= n; i += 2) line(r, v[i], v[i + 1]);
            if (i + 6 <= n) curve(r, v[i], v[i + 1], v[i + 2], v[i + 3], v[i + 4], v[i + 5]);
            break;
        case 26: case 27: {
            double first = n & 1 ? v[i++] : 0;
            for (; i + 4 <= n; i += 4, first = 0)
                if (b == 26) curve(r, first, v[i], v[i + 1], v[i + 2], 0, v[i + 3]);
                else curve(r, v[i], first, v[i + 1], v[i + 2], v[i + 3], 0);
            break;
        }
        case 30: turns(r, false); break;
        case 31: turns(r, true); break;
        case 10: call(r, r->subrs, depth); continue;
        case 29: call(r, f->gsubrs, depth); continue;
        case 11: return;
        case 12: flex(r, (int)r8(f, p++)); break;
        case 14: r->over = true; break;
        default: break;
        }
        r->n = 0;
    }
}

static int part_of(const Font *f, int g)
{
    u32 at = f->fd_select;
    if (!at) return 0;
    if (r8(f, at) == 0) return (int)r8(f, at + 1 + (u32)g);
    int lo = 0, hi = (int)r16(f, at + 1);
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if ((int)r16(f, at + 3 + (u32)mid * 3) <= g) lo = mid; else hi = mid;
    }
    return (int)r8(f, at + 5 + (u32)lo * 3);
}

void cff_outline(const Font *f, int g, Path *out)
{
    Span s = index_item(f, f->chars, g);
    Run r = { .f = f, .out = out, .left = 200000, .subrs = f->subrs };
    if (!s.at) return;
    if (f->fd_array) r.subrs = routines(f, index_item(f, f->fd_array, part_of(f, g)));
    run(&r, s, 0);
    if (r.open) path_close(out);
}
