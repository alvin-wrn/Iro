/* WebP with loss: a key frame of VP8 (RFC 6386). It is guessed and corrected in
   order; smoothing goes in several rows at once, each one behind the one above. */
#include "files/vp8_tables.h"
#include "files/webp.h"
#include "jobs/jobs.h"
#include "platform/win.h"

/* ---- bits, each with how likely it is ---- */

typedef struct { const u8 *p, *end; u64 v; u32 range; int n; } In;

static In in_open(const u8 *p, size_t n) { return (In){ p, p + n, 0, 255, -8 }; }

static inline int bit(In *s, int prob)
{
    if (s->n < 0) do { s->v = s->v << 8 | (s->p < s->end ? *s->p++ : 0); s->n += 8; } while (s->n < 48);
    u32 split = 1 + (((s->range - 1) * (u32)prob) >> 8);
    u64 big = (u64)split << s->n;
    int r = s->v >= big;
    if (r) { s->v -= big; s->range -= split; } else s->range = split;
    int k = __builtin_clz(s->range) - 24;
    s->range <<= k;
    s->n -= k;
    return r;
}

static int number(In *s, int n) { int v = 0; while (n--) v = v << 1 | bit(s, 128); return v; }
static int maybe(In *s, int n) { if (!number(s, 1)) return 0; int v = number(s, n); return number(s, 1) ? -v : v; }     /* with its sign, or 0 */

/* ---- the picture ---- */

enum { W_DC, W_TM, W_V, W_H, W_RD, W_VR, W_LD, W_VL, W_HD, W_HU };

typedef struct { int y1[2], y2[2], uv[2]; } Steps;
typedef struct { u8 limit, inner, sharp, inside; } Smooth;
typedef struct {
    int w, h, mw, mh, ys, cs;           /* in pixels, in squares of 16, and from row to row */
    u8 *y, *u, *v;                      /* with a margin of one square above and at the left */
    u8 coef[4 * 8 * 3 * 11];
    Steps step[4];
    Smooth smooth[4][2], *sm;
    bool simple;
    volatile LONG *upto;
    u32 *px;
    int stride;
} Vp8;

static int signs(In *s, const u8 *p)
{
    static const u8 more[4][12] = { { 173, 148, 140 }, { 176, 155, 140, 135 }, { 180, 157, 141, 134, 130 }, { 254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129 } };
    if (!bit(s, p[3])) return !bit(s, p[4]) ? 2 : 3 + bit(s, p[5]);
    if (!bit(s, p[6])) {
        if (!bit(s, p[7])) return 5 + bit(s, 159);
        int v = 7 + 2 * bit(s, 165);
        return v + bit(s, 145);
    }
    int a = bit(s, p[8]), c = 2 * a + bit(s, p[9 + a]), v = 0;
    for (const u8 *t = more[c]; *t; t++) v = v * 2 + bit(s, *t);
    return v + 3 + (8 << c);
}

/* Returns one more than the place of the last one. */
static int coefs(In *s, const u8 *kind, int around, const int *step, int i, i16 *out)
{
    static const u8 band[17] = { 0, 1, 2, 3, 6, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 7, 0 }, zigzag[16] = { 0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15 };
    const u8 *p = kind + band[i] * 33 + around * 11;
    for (; i < 16; i++) {
        if (!bit(s, p[0])) return i;
        while (!bit(s, p[1])) {
            if (++i == 16) return 16;
            p = kind + band[i] * 33;
        }
        const u8 *next = kind + band[i + 1] * 33;
        int v = 1;
        if (!bit(s, p[2])) p = next + 11; else { v = signs(s, p); p = next + 22; }
        out[zigzag[i]] = (i16)((bit(s, 128) ? -v : v) * step[i > 0]);
    }
    return 16;
}

static inline u8 clip(int v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }

static void correct(const i16 *c, u8 *o, int s)
{
    /* damaged files bring numbers out of all measure: they go round instead of being undefined */
#define TIMES(a, k) ((i32)((u32)(a) * (k)) >> 16)
#define M1(a) (TIMES(a, 20091u) + (a))
#define M2(a) TIMES(a, 35468u)
    int t[16];
    if (!c[1] && !c[2] && !c[3] && !c[4] && !c[5] && !c[6] && !c[7] && !c[8] && !c[9] && !c[10] && !c[11] && !c[12] && !c[13] && !c[14] && !c[15]) {
        int d = (c[0] + 4) >> 3;
        for (int y = 0; d && y < 4; y++, o += s) for (int x = 0; x < 4; x++) o[x] = clip(o[x] + d);
        return;
    }
    for (int i = 0; i < 4; i++) {
        int a = c[i] + c[8 + i], b = c[i] - c[8 + i], e = M2(c[4 + i]) - M1(c[12 + i]), d = M1(c[4 + i]) + M2(c[12 + i]);
        t[i * 4] = a + d; t[i * 4 + 1] = b + e; t[i * 4 + 2] = b - e; t[i * 4 + 3] = a - d;
    }
    for (int i = 0; i < 4; i++, o += s) {
        int f = t[i] + 4, a = f + t[8 + i], b = f - t[8 + i], e = M2(t[4 + i]) - M1(t[12 + i]), d = M1(t[4 + i]) + M2(t[12 + i]);
        o[0] = clip(o[0] + ((a + d) >> 3)); o[1] = clip(o[1] + ((b + e) >> 3)); o[2] = clip(o[2] + ((b - e) >> 3)); o[3] = clip(o[3] + ((a - d) >> 3));
    }
}

/* The sixteen averages, that are kept apart. */
static void spread(const i16 *c, i16 (*out)[16])
{
    int t[16];
    for (int i = 0; i < 4; i++) {
        int a = c[i] + c[12 + i], b = c[4 + i] + c[8 + i], d = c[4 + i] - c[8 + i], e = c[i] - c[12 + i];
        t[i] = a + b; t[8 + i] = a - b; t[4 + i] = e + d; t[12 + i] = e - d;
    }
    for (int i = 0; i < 4; i++) {
        const int *r = t + i * 4;
        int f = r[0] + 3, a = f + r[3], b = r[1] + r[2], d = r[1] - r[2], e = f - r[3];
        out[i * 4][0] = (i16)((a + b) >> 3); out[i * 4 + 1][0] = (i16)((e + d) >> 3); out[i * 4 + 2][0] = (i16)((a - b) >> 3); out[i * 4 + 3][0] = (i16)((e - d) >> 3);
    }
}

/* ---- guessing from what is around ---- */

static void plus(u8 *o, int s, int n)
{
    const u8 *t = o - s;
    for (int y = 0; y < n; y++, o += s) { int d = o[-1] - t[-1]; for (int x = 0; x < n; x++) o[x] = clip(t[x] + d); }
}

static void guess(u8 *o, int s, int n, int way, bool left, bool up)
{
    if (way == W_TM) { plus(o, s, n); return; }
    if (way == W_V) { for (int y = 0; y < n; y++) memcpy(o + y * s, o - s, (size_t)n); return; }
    if (way == W_H) { for (int y = 0; y < n; y++) memset(o + y * s, o[y * s - 1], (size_t)n); return; }
    int sum = 0, bits = n == 16 ? 4 : 3;
    if (up) for (int i = 0; i < n; i++) sum += o[i - s];
    if (left) for (int i = 0; i < n; i++) sum += o[i * s - 1];
    int v = !up && !left ? 128 : up && left ? (sum + n) >> (bits + 1) : (sum + n / 2) >> bits;
    for (int y = 0; y < n; y++) memset(o + y * s, v, (size_t)n);
}

static void guess4(u8 *o, int s, int way, const u8 *right)
{
#define A3(a, b, c) (u8)(((a) + 2 * (b) + (c) + 2) >> 2)
#define A2(a, b) (u8)(((a) + (b) + 1) >> 1)
#define O(x, y) o[(x) + (y) * s]
    const u8 *t = o - s;
    int X = t[-1], A = t[0], B = t[1], C = t[2], D = t[3], E = right[0], F = right[1], G = right[2], H = right[3];
    int I = o[-1], J = o[s - 1], K = o[2 * s - 1], L = o[3 * s - 1];
    switch (way) {
    case W_DC: { int v = (A + B + C + D + I + J + K + L + 4) >> 3; for (int y = 0; y < 4; y++) memset(o + y * s, v, 4); break; }
    case W_TM: plus(o, s, 4); break;
    case W_V: { u8 r[4] = { A3(X, A, B), A3(A, B, C), A3(B, C, D), A3(C, D, E) }; for (int y = 0; y < 4; y++) memcpy(o + y * s, r, 4); break; }
    case W_H: memset(o, A3(X, I, J), 4); memset(o + s, A3(I, J, K), 4); memset(o + 2 * s, A3(J, K, L), 4); memset(o + 3 * s, A3(K, L, L), 4); break;
    case W_RD:
        O(0, 3) = A3(J, K, L); O(1, 3) = O(0, 2) = A3(I, J, K); O(2, 3) = O(1, 2) = O(0, 1) = A3(X, I, J);
        O(3, 3) = O(2, 2) = O(1, 1) = O(0, 0) = A3(A, X, I); O(3, 2) = O(2, 1) = O(1, 0) = A3(B, A, X); O(3, 1) = O(2, 0) = A3(C, B, A); O(3, 0) = A3(D, C, B);
        break;
    case W_LD:
        O(0, 0) = A3(A, B, C); O(1, 0) = O(0, 1) = A3(B, C, D); O(2, 0) = O(1, 1) = O(0, 2) = A3(C, D, E); O(3, 0) = O(2, 1) = O(1, 2) = O(0, 3) = A3(D, E, F);
        O(3, 1) = O(2, 2) = O(1, 3) = A3(E, F, G); O(3, 2) = O(2, 3) = A3(F, G, H); O(3, 3) = A3(G, H, H);
        break;
    case W_VR:
        O(0, 0) = O(1, 2) = A2(X, A); O(1, 0) = O(2, 2) = A2(A, B); O(2, 0) = O(3, 2) = A2(B, C); O(3, 0) = A2(C, D);
        O(0, 3) = A3(K, J, I); O(0, 2) = A3(J, I, X); O(0, 1) = O(1, 3) = A3(I, X, A); O(1, 1) = O(2, 3) = A3(X, A, B); O(2, 1) = O(3, 3) = A3(A, B, C); O(3, 1) = A3(B, C, D);
        break;
    case W_VL:
        O(0, 0) = A2(A, B); O(1, 0) = O(0, 2) = A2(B, C); O(2, 0) = O(1, 2) = A2(C, D); O(3, 0) = O(2, 2) = A2(D, E);
        O(0, 1) = A3(A, B, C); O(1, 1) = O(0, 3) = A3(B, C, D); O(2, 1) = O(1, 3) = A3(C, D, E); O(3, 1) = O(2, 3) = A3(D, E, F); O(3, 2) = A3(E, F, G); O(3, 3) = A3(F, G, H);
        break;
    case W_HU:
        O(0, 0) = A2(I, J); O(2, 0) = O(0, 1) = A2(J, K); O(2, 1) = O(0, 2) = A2(K, L); O(1, 0) = A3(I, J, K); O(3, 0) = O(1, 1) = A3(J, K, L); O(3, 1) = O(1, 2) = A3(K, L, L);
        O(3, 2) = O(2, 2) = O(0, 3) = O(1, 3) = O(2, 3) = O(3, 3) = (u8)L;
        break;
    case W_HD:
        O(0, 0) = O(2, 1) = A2(I, X); O(0, 1) = O(2, 2) = A2(J, I); O(0, 2) = O(2, 3) = A2(K, J); O(0, 3) = A2(L, K);
        O(3, 0) = A3(A, B, C); O(2, 0) = A3(X, A, B); O(1, 0) = O(3, 1) = A3(I, X, A); O(1, 1) = O(3, 2) = A3(J, I, X); O(1, 2) = O(3, 3) = A3(K, J, I); O(1, 3) = A3(L, K, J);
        break;
    }
}

/* ---- smoothing where squares meet ---- */

static inline int to7(int v) { return v < -128 ? -128 : v > 127 ? 127 : v; }
static inline int to4(int v) { return v < -16 ? -16 : v > 15 ? 15 : v; }

/* n places along a border; a: across it, l: along it. How: 0 the simple way, 1 between squares, 2 inside one. */
static void border(u8 *p, int a, int l, int n, int how, int limit, int inner, int sharp)
{
    for (limit = limit * 2 + 1; n--; p += l) {
        int p1 = p[-2 * a], p0 = p[-a], q0 = p[0], q1 = p[a];
        if (4 * abs(p0 - q0) + abs(p1 - q1) > limit) continue;
        int d = 3 * (q0 - p0);
        if (how) {
            int p3 = p[-4 * a], p2 = p[-3 * a], q2 = p[2 * a], q3 = p[3 * a];
            if (abs(p3 - p2) > inner || abs(p2 - p1) > inner || abs(p1 - p0) > inner || abs(q3 - q2) > inner || abs(q2 - q1) > inner || abs(q1 - q0) > inner) continue;
            if (abs(p1 - p0) <= sharp && abs(q1 - q0) <= sharp) {
                if (how == 1) {
                    d = to7(d + to7(p1 - q1));
                    int x = (27 * d + 63) >> 7, y = (18 * d + 63) >> 7, z = (9 * d + 63) >> 7;
                    p[-3 * a] = clip(p2 + z); p[-2 * a] = clip(p1 + y); p[-a] = clip(p0 + x); p[0] = clip(q0 - x); p[a] = clip(q1 - y); p[2 * a] = clip(q2 - z);
                } else {
                    int x = to4((d + 4) >> 3), y = to4((d + 3) >> 3), z = (x + 1) >> 1;
                    p[-2 * a] = clip(p1 + z); p[-a] = clip(p0 + y); p[0] = clip(q0 - x); p[a] = clip(q1 - z);
                }
                continue;
            }
        }
        d += to7(p1 - q1);
        p[-a] = clip(p0 + to4((d + 3) >> 3));
        p[0] = clip(q0 - to4((d + 4) >> 3));
    }
}

static void smooth(int my, void *ctx)
{
    const Vp8 *f = ctx;
    int ys = f->ys, cs = f->cs, k = !f->simple;
    for (int mx = 0; mx < f->mw; mx++) {
        /* what is above has to be done as far as this one can touch */
        for (int need = my && !(mx & 7) ? imin(f->mw, mx + 9) : 0, spin = 0; need && f->upto[my - 1] < need; spin++) { if (spin < 200) YieldProcessor(); else SwitchToThread(); }
        const Smooth *m = &f->sm[my * f->mw + mx];
        u8 *y = f->y + my * 16 * ys + mx * 16, *c[2] = { f->u + my * 8 * cs + mx * 8, f->v + my * 8 * cs + mx * 8 };
        if (m->limit) {
            int in_ = m->inner, sh = m->sharp, lim = m->limit;
            if (mx) { border(y, 1, ys, 16, k, lim + 4, in_, sh); if (k) for (int i = 0; i < 2; i++) border(c[i], 1, cs, 8, 1, lim + 4, in_, sh); }
            if (m->inside) { for (int x = 4; x < 16; x += 4) border(y + x, 1, ys, 16, k * 2, lim, in_, sh); if (k) for (int i = 0; i < 2; i++) border(c[i] + 4, 1, cs, 8, 2, lim, in_, sh); }
            if (my) { border(y, ys, 1, 16, k, lim + 4, in_, sh); if (k) for (int i = 0; i < 2; i++) border(c[i], cs, 1, 8, 1, lim + 4, in_, sh); }
            if (m->inside) { for (int x = 4; x < 16; x += 4) border(y + x * ys, ys, 1, 16, k * 2, lim, in_, sh); if (k) for (int i = 0; i < 2; i++) border(c[i] + 4 * cs, cs, 1, 8, 2, lim, in_, sh); }
        }
        if ((mx & 7) == 7 || mx + 1 == f->mw) InterlockedExchange(&f->upto[my], mx + 1);
    }
}

/* ---- colour ---- */

static inline u32 level(int v) { v >>= 6; return (u32)(v < 0 ? 0 : v > 255 ? 255 : v); }

static void colors(int i, void *ctx)
{
    const Vp8 *f = ctx;
    int cw = (f->w + 1) / 2, ch = (f->h + 1) / 2;
    for (int y = i * 16; y < imin(f->h, i * 16 + 16); y++) {
        const u8 *l = f->y + y * f->ys;
        int c0 = y >> 1, c1 = iclamp(c0 + (y & 1 ? 1 : -1), 0, ch - 1);
        const u8 *u0 = f->u + c0 * f->cs, *u1 = f->u + c1 * f->cs, *v0 = f->v + c0 * f->cs, *v1 = f->v + c1 * f->cs;
        u32 *o = f->px + (size_t)y * (size_t)f->stride;
        for (int x = 0; x < f->w; x++) {
            int a = x >> 1, b = iclamp(a + (x & 1 ? 1 : -1), 0, cw - 1);
            int u = (((u0[a] + 3 * (u0[b] + u1[a]) + u1[b] + 8) >> 3) + u0[a]) >> 1, v = (((v0[a] + 3 * (v0[b] + v1[a]) + v1[b] + 8) >> 3) + v0[a]) >> 1;
            int t = l[x] * 19077 >> 8;
            o[x] = 0xFF000000u | level(t + (v * 26149 >> 8) - 14234) << 16 | level(t - (u * 6419 >> 8) - (v * 13320 >> 8) + 8708) << 8 | level(t + (u * 33050 >> 8) - 17685);
        }
    }
}

/* ---- all of it ---- */

bool vp8_size(const u8 *p, size_t n, int *w, int *h)
{
    if (n < 10 || (p[0] & 1) || p[3] != 0x9D || p[4] != 1 || p[5] != 0x2A) return false;
    *w = (p[6] | p[7] << 8) & 0x3FFF;
    *h = (p[8] | p[9] << 8) & 0x3FFF;
    return *w && *h;
}

typedef struct { u8 ways[4], y[4], u[2], v[2], dc; } Beside;

static void squares(Vp8 *f, In *s, In *part, int parts, const u8 *zones, bool zoned, int skip)
{
    Beside *top = mem_alloc((size_t)f->mw * sizeof *top);
    for (int my = 0; my < f->mh; my++) {
        Beside left = { 0 };
        In *t = &part[my & (parts - 1)];
        for (int mx = 0; mx < f->mw; mx++) {
            Beside *up = &top[mx];
            u8 ways[16] = { 0 };
            int zone = zoned ? !bit(s, zones[0]) ? bit(s, zones[1]) : 2 + bit(s, zones[2]) : 0, way = 0;
            bool empty = skip >= 0 && bit(s, skip), small = !bit(s, 145);
            if (small) {
                for (int i = 0; i < 16; i++) {
                    const u8 *p = vp8_ways[up->ways[i & 3]][left.ways[i >> 2]];
                    int v = !bit(s, p[0]) ? W_DC : !bit(s, p[1]) ? W_TM : !bit(s, p[2]) ? W_V
                        : !bit(s, p[3]) ? !bit(s, p[4]) ? W_H : !bit(s, p[5]) ? W_RD : W_VR
                        : !bit(s, p[6]) ? W_LD : !bit(s, p[7]) ? W_VL : !bit(s, p[8]) ? W_HD : W_HU;
                    ways[i] = up->ways[i & 3] = left.ways[i >> 2] = (u8)v;
                }
            } else {
                way = bit(s, 156) ? bit(s, 128) ? W_TM : W_H : bit(s, 163) ? W_V : W_DC;
                memset(up->ways, way, 4);
                memset(left.ways, way, 4);
            }
            int soft = !bit(s, 142) ? W_DC : !bit(s, 114) ? W_V : bit(s, 183) ? W_TM : W_H;

            i16 c[24][16] = { { 0 } };
            bool some = false;
            if (!empty) {
                const Steps *q = &f->step[zone];
                int first = 0;
                const u8 *kind = f->coef + 3 * 264;
                if (!small) {
                    i16 dc[16] = { 0 };
                    up->dc = left.dc = coefs(t, f->coef + 264, up->dc + left.dc, q->y2, 0, dc) > 0;
                    spread(dc, c);
                    first = 1;
                    kind = f->coef;
                }
                for (int i = 0; i < 16; i++) { up->y[i & 3] = left.y[i >> 2] = coefs(t, kind, up->y[i & 3] + left.y[i >> 2], q->y1, first, c[i]) > first; some |= up->y[i & 3] || c[i][0]; }
                for (int k = 0; k < 2; k++) {
                    u8 *a = k ? up->v : up->u, *b = k ? left.v : left.u;
                    for (int i = 0; i < 4; i++) { a[i & 1] = b[i >> 1] = coefs(t, f->coef + 2 * 264, a[i & 1] + b[i >> 1], q->uv, 0, c[16 + k * 4 + i]) > 0; some |= a[i & 1]; }
                }
            } else {
                memset(up->y, 0, 4); memset(up->u, 0, 2); memset(up->v, 0, 2);
                memset(left.y, 0, 4); memset(left.u, 0, 2); memset(left.v, 0, 2);
                if (!small) up->dc = left.dc = 0;
            }
            if (f->sm) { Smooth *m = &f->sm[my * f->mw + mx]; *m = f->smooth[zone][small]; m->inside |= some; }

            u8 *y = f->y + my * 16 * f->ys + mx * 16;
            if (small) {
                u8 right[4];
                if (my && mx + 1 == f->mw) memset(right, y[15 - f->ys], 4); else memcpy(right, y + 16 - f->ys, 4);
                for (int i = 0; i < 16; i++) {
                    u8 *o = y + (i >> 2) * 4 * f->ys + (i & 3) * 4, next[4];
                    memcpy(next, (i & 3) == 3 ? right : o + 4 - f->ys, 4);
                    guess4(o, f->ys, ways[i], next);
                    if (some) correct(c[i], o, f->ys);
                }
            } else {
                guess(y, f->ys, 16, way, mx > 0, my > 0);
                if (some) for (int i = 0; i < 16; i++) correct(c[i], y + (i >> 2) * 4 * f->ys + (i & 3) * 4, f->ys);
            }
            for (int k = 0; k < 2; k++) {
                u8 *o = (k ? f->v : f->u) + my * 8 * f->cs + mx * 8;
                guess(o, f->cs, 8, soft, mx > 0, my > 0);
                if (some) for (int i = 0; i < 4; i++) correct(c[16 + k * 4 + i], o + (i >> 1) * 4 * f->cs + (i & 1) * 4, f->cs);
            }
        }
    }
    mem_free(top);
}

static void edges(u8 *p, int s, int w, int h)
{
    memset(p - s - 1, 127, (size_t)w + 5);
    for (int y = 0; y < h; y++) p[y * s - 1] = 129;
}

bool vp8_read(const u8 *p, size_t n, u32 *px, int stride)
{
    Vp8 f = { .px = px, .stride = stride };
    if (!vp8_size(p, n, &f.w, &f.h)) return false;
    size_t head = (size_t)(p[0] | p[1] << 8 | p[2] << 16) >> 5;
    p += 10;
    n -= 10;
    if (head > n) return false;
    In s = in_open(p, head), part[8];
    p += head;
    n -= head;
    number(&s, 2);
    bool zoned = false, zones = number(&s, 1), whole = false;
    int zq[4] = { 0 }, zf[4] = { 0 }, ref = 0, small = 0;
    u8 zp[3] = { 255, 255, 255 };
    if (zones) {
        zoned = number(&s, 1);
        if (number(&s, 1)) {
            whole = number(&s, 1);
            for (int i = 0; i < 4; i++) zq[i] = maybe(&s, 7);
            for (int i = 0; i < 4; i++) zf[i] = maybe(&s, 6);
        }
        if (zoned) for (int i = 0; i < 3; i++) if (number(&s, 1)) zp[i] = (u8)number(&s, 8);
    }
    f.simple = number(&s, 1);
    int strong = number(&s, 6), sharp = number(&s, 3);
    bool by_way = number(&s, 1);
    if (by_way && number(&s, 1)) for (int i = 0; i < 8; i++) { int v = maybe(&s, 6); if (i == 0) ref = v; if (i == 4) small = v; }
    int parts = 1 << number(&s, 2);
    if (n < (size_t)(parts - 1) * 3) return false;
    const u8 *sizes = p;
    p += (parts - 1) * 3;
    n -= (size_t)(parts - 1) * 3;
    for (int i = 0; i < parts; i++) {
        size_t k = i + 1 < parts ? (size_t)(sizes[i * 3] | sizes[i * 3 + 1] << 8 | sizes[i * 3 + 2] << 16) : n;
        if (k > n) k = n;
        part[i] = in_open(p, k);
        p += k;
        n -= k;
    }
    int q = number(&s, 7), dq[5];
    for (int i = 0; i < 5; i++) dq[i] = maybe(&s, 4);
    for (int i = 0; i < 4; i++) {
        int v = zones ? whole ? zq[i] : q + zq[i] : q;
#define AT(d, most) iclamp(v + (d), 0, most)
        f.step[i] = (Steps){ { vp8_dc[AT(dq[0], 127)], vp8_ac[AT(0, 127)] }, { vp8_dc[AT(dq[1], 127)] * 2, imax(8, vp8_ac[AT(dq[2], 127)] * 155 / 100) }, { vp8_dc[AT(dq[3], 117)], vp8_ac[AT(dq[4], 127)] } };
        for (int k = 0; k < 2; k++) {
            int l = zones ? whole ? zf[i] : strong + zf[i] : strong;
            if (by_way) l += ref + (k ? small : 0);
            l = iclamp(l, 0, 63);
            int in_ = sharp > 4 ? l >> 2 : sharp ? l >> 1 : l;
            if (sharp) in_ = imin(in_, 9 - sharp);
            in_ = imax(in_, 1);
            f.smooth[i][k] = (Smooth){ (u8)(l ? 2 * l + in_ : 0), (u8)in_, (u8)(l >= 40 ? 2 : l >= 15), (u8)k };
        }
    }
    number(&s, 1);
    for (int i = 0; i < COUNT(vp8_coefs); i++) f.coef[i] = bit(&s, vp8_change[i]) ? (u8)number(&s, 8) : vp8_coefs[i];
    int skip = number(&s, 1) ? number(&s, 8) : -1;

    f.mw = (f.w + 15) / 16;
    f.mh = (f.h + 15) / 16;
    f.ys = f.mw * 16 + 32;
    f.cs = f.mw * 8 + 32;
    size_t ny = (size_t)f.ys * (size_t)(f.mh * 16 + 1), nc = (size_t)f.cs * (size_t)(f.mh * 8 + 1);
    u8 *all = malloc(ny + nc * 2);
    if (!all) return false;
    f.y = all + f.ys + 16;
    f.u = all + ny + f.cs + 16;
    f.v = f.u + nc;
    edges(f.y, f.ys, f.mw * 16, f.mh * 16);
    edges(f.u, f.cs, f.mw * 8, f.mh * 8);
    edges(f.v, f.cs, f.mw * 8, f.mh * 8);
    if (strong) f.sm = mem_alloc((size_t)f.mw * (size_t)f.mh * sizeof *f.sm);
    squares(&f, &s, part, parts, zp, zoned, skip);
    if (f.sm) {
        f.upto = mem_alloc((size_t)f.mh * sizeof *f.upto);
        jobs_for(f.mh, smooth, &f);
        mem_free((void *)f.upto);
        mem_free(f.sm);
    }
    jobs_for((f.h + 15) / 16, colors, &f);
    free(all);
    return true;
}
