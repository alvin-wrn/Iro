/* WebP without loss: prefix codes, repeated pieces, and up to four changes to undo. */
#include "core/prefix.h"
#include "files/webp.h"
#include "jobs/jobs.h"

#define ROWS 32

typedef struct { Prefix c[5]; } Group;          /* green and lengths, red, blue, alpha, distances */

/* ---- codes ---- */

static bool code(Bits *b, Prefix *c, int n)
{
    u8 len[256 + 24 + 2048] = { 0 };
    if (bits_get(b, 1)) {
        int two = (int)bits_get(b, 1), one = (int)bits_get(b, bits_get(b, 1) ? 8 : 1);
        if (one >= n) return false;
        if (!two) { prefix_one(c, one); return !b->over; }
        two = (int)bits_get(b, 8);
        if (two >= n) return false;
        if (two == one) { prefix_one(c, one); return !b->over; }
        len[one] = len[two] = 1;
        prefix_make(c, len, n);
        return !b->over;
    }
    static const u8 order[19] = { 17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    u8 first[19] = { 0 };
    int many = (int)bits_get(b, 4) + 4, used = 0, which = 0, prev = 8, left = n;
    for (int i = 0; i < many; i++) if ((first[order[i]] = (u8)bits_get(b, 3)) != 0) { used++; which = order[i]; }
    if (bits_get(b, 1)) { int k = 2 + 2 * (int)bits_get(b, 3); left = 2 + (int)bits_get(b, k); if (left > n) return false; }
    if (b->over || !used || (used > 1 && !prefix_whole(first, 19))) return false;
    Prefix lens;
    if (used == 1) prefix_one(&lens, which); else prefix_make(&lens, first, 19);
    bool ok = true;
    for (int i = 0; i < n && left-- > 0;) {
        int v = prefix_get(b, &lens);
        if (v < 16) { len[i++] = (u8)v; if (v) prev = v; continue; }
        int k = v == 16 ? 3 + (int)bits_get(b, 2) : v == 17 ? 3 + (int)bits_get(b, 3) : 11 + (int)bits_get(b, 7);
        if (k > n - i) { ok = false; break; }
        memset(len + i, v == 16 ? prev : 0, (size_t)k);
        i += k;
    }
    prefix_free(&lens);
    if (!ok || b->over) return false;
    used = 0;
    for (int i = 0; i < n; i++) if (len[i]) { used++; which = i; }
    if (used == 1) { prefix_one(c, which); return true; }
    if (!used || !prefix_whole(len, n)) return false;
    prefix_make(c, len, n);
    return true;
}

/* ---- pixels ---- */

static int far_code(Bits *b, int v)
{
    if (v < 4) return v + 1;
    int more = (v - 2) >> 1;
    return ((2 + (v & 1)) << more) + (int)bits_get(b, more) + 1;
}

int vp8l_distance(int v, int w)
{
    static const u8 near_[120] = {
        24, 7, 23, 25, 40, 6, 39, 41, 22, 26, 38, 42, 56, 5, 55, 57, 21, 27, 54, 58, 37, 43, 72, 4, 71, 73, 20, 28, 53, 59, 70, 74, 36, 44, 88, 69, 75, 52, 60, 3,
        87, 89, 19, 29, 86, 90, 35, 45, 68, 76, 85, 91, 51, 61, 104, 2, 103, 105, 18, 30, 102, 106, 34, 46, 84, 92, 67, 77, 101, 107, 50, 62, 120, 1, 119, 121, 83, 93, 17, 31,
        100, 108, 66, 78, 118, 122, 33, 47, 117, 123, 49, 63, 99, 109, 82, 94, 0, 116, 124, 65, 79, 16, 32, 98, 110, 48, 115, 125, 81, 95, 64, 114, 126, 97, 111, 80, 113, 127, 96, 112,
    };
    if (v > 120) return v - 120;
    int k = near_[v - 1];
    return imax(1, (k >> 4) * w + 8 - (k & 15));
}

/* The pixels as they were written; the big one may use different codes in each zone. */
static bool pixels(Bits *b, int w, int h, u32 *px, bool main_)
{
    int cache = 0, groups = 1, side = 0, gw = 0;
    u32 *zone = NULL, *seen = NULL;
    if (bits_get(b, 1) && ((cache = (int)bits_get(b, 4)) < 1 || cache > 11)) return false;
    if (main_ && bits_get(b, 1)) {
        side = (int)bits_get(b, 3) + 2;
        gw = (w + (1 << side) - 1) >> side;
        int gh = (h + (1 << side) - 1) >> side;
        zone = mem_alloc((size_t)gw * (size_t)gh * 4);
        if (!pixels(b, gw, gh, zone, false)) { mem_free(zone); return false; }
        for (int i = 0; i < gw * gh; i++) { zone[i] = zone[i] >> 8 & 0xFFFF; groups = imax(groups, (int)zone[i] + 1); }
    }
    const int size[5] = { 256 + 24 + (cache ? 1 << cache : 0), 256, 256, 256, 40 };
    Group *g = mem_alloc((size_t)groups * sizeof *g), *now = g;
    bool ok = !b->over;
    for (int i = 0; i < groups && ok; i++) for (int k = 0; k < 5 && ok; k++) ok = code(b, &g[i].c[k], size[k]);
    if (cache) seen = mem_alloc((size_t)4 << cache);
    size_t at = 0, all = (size_t)w * (size_t)h, kept = 0;
    int x = 0, y = 0, mask = (1 << side) - 1;
#define KEEP(c) (seen[((c) * 0x1E35A7BDu) >> (32 - cache)] = (c))
    while (ok && at < all) {
        if (zone && !(x & mask)) now = &g[zone[(size_t)(y >> side) * (size_t)gw + (size_t)(x >> side)]];
        int v = prefix_get(b, &now->c[0]);
        if (v < 256) {
            u32 r = (u32)prefix_get(b, &now->c[1]), l = (u32)prefix_get(b, &now->c[2]), a = (u32)prefix_get(b, &now->c[3]);
            px[at++] = a << 24 | r << 16 | (u32)v << 8 | l;
            if (++x == w) { x = 0; y++; }
        } else if (v < 256 + 24) {
            size_t n = (size_t)far_code(b, v - 256), d = (size_t)vp8l_distance(far_code(b, prefix_get(b, &now->c[4])), w);
            if (d > at || b->over) { ok = false; break; }
            if (n > all - at) n = all - at;
            for (size_t i = 0; i < n; i++) px[at + i] = px[at + i - d];
            at += n;
            for (x += (int)n; x >= w; x -= w) y++;
            if (zone && at < all) now = &g[zone[(size_t)(y >> side) * (size_t)gw + (size_t)(x >> side)]];
        } else {
            if (kept < at) for (; kept < at; kept++) KEEP(px[kept]);
            px[at++] = seen[v - 280];
            if (++x == w) { x = 0; y++; }
        }
        if (b->over) ok = false;
    }
    for (int i = 0; i < groups; i++) for (int k = 0; k < 5; k++) prefix_free(&g[i].c[k]);
    mem_free(g);
    mem_free(zone);
    mem_free(seen);
    return ok;
}

/* ---- what was done to them, undone ---- */

typedef struct { int kind, side, w; u32 *data; int colors; } Change;
typedef struct { const Change *c; u32 *px; const u32 *from; int w, h; } Undo;

static u32 add(u32 a, u32 b) { return (((a & 0xFF00FF00u) + (b & 0xFF00FF00u)) & 0xFF00FF00u) | (((a & 0x00FF00FFu) + (b & 0x00FF00FFu)) & 0x00FF00FFu); }
static u32 mean(u32 a, u32 b) { return (((a ^ b) & 0xFEFEFEFEu) >> 1) + (a & b); }
static int part(u32 c, int k) { return (int)(c >> k & 255); }

static u32 select_(u32 l, u32 t, u32 tl)
{
    int a = 0;
    for (int k = 0; k < 32; k += 8) a += abs(part(t, k) - part(tl, k)) - abs(part(l, k) - part(tl, k));
    return a < 0 ? l : t;
}

static u32 both(u32 a, u32 b, u32 c)
{
    u32 r = 0;
    for (int k = 0; k < 32; k += 8) r |= (u32)iclamp(part(a, k) + part(b, k) - part(c, k), 0, 255) << k;
    return r;
}

static u32 half(u32 a, u32 b)
{
    u32 r = 0;
    for (int k = 0; k < 32; k += 8) r |= (u32)iclamp(part(a, k) + (part(a, k) - part(b, k)) / 2, 0, 255) << k;
    return r;
}

static void guessed(const Change *c, u32 *px, int w, int h)
{
    px[0] = add(px[0], 0xFF000000u);
    for (int x = 1; x < w; x++) px[x] = add(px[x], px[x - 1]);
    for (int y = 1; y < h; y++) {
        u32 *p = px + (size_t)y * (size_t)w;
        const u32 *way = c->data + (size_t)(y >> c->side) * (size_t)c->w;
        p[0] = add(p[0], p[-w]);
        for (int x = 1; x < w;) {
            int end = imin(w, ((x >> c->side) + 1) << c->side), how = (int)(way[x >> c->side] >> 8 & 15);
#define EACH(g) for (; x < end; x++) { u32 l = p[x - 1]; const u32 *t = p + x - w; (void)l; (void)t; p[x] = add(p[x], g); } break
            switch (how) {
            case 1: EACH(l);
            case 2: EACH(t[0]);
            case 3: EACH(t[1]);
            case 4: EACH(t[-1]);
            case 5: EACH(mean(mean(l, t[1]), t[0]));
            case 6: EACH(mean(l, t[-1]));
            case 7: EACH(mean(l, t[0]));
            case 8: EACH(mean(t[-1], t[0]));
            case 9: EACH(mean(t[0], t[1]));
            case 10: EACH(mean(mean(l, t[-1]), mean(t[0], t[1])));
            case 11: EACH(select_(l, t[0], t[-1]));
            case 12: EACH(both(l, t[0], t[-1]));
            case 13: EACH(half(mean(l, t[0]), t[-1]));
            default: EACH(0xFF000000u);
            }
        }
    }
}

static int moved(u32 a, u32 b) { return (int)(int8_t)(a & 255) * (int)(int8_t)(b & 255) >> 5; }

static void rows(int i, void *ctx)
{
    const Undo *u = ctx;
    const Change *c = u->c;
    for (int y = i * ROWS; y < imin(u->h, (i + 1) * ROWS); y++) {
        u32 *p = u->px + (size_t)y * (size_t)u->w;
        if (c->kind == 2) for (int x = 0; x < u->w; x++) { u32 g = p[x] >> 8 & 255; p[x] = (p[x] & 0xFF00FF00u) | (((p[x] & 0x00FF00FFu) + (g << 16 | g)) & 0x00FF00FFu); }
        else if (c->kind == 1) {
            const u32 *m = c->data + (size_t)(y >> c->side) * (size_t)c->w;
            for (int x = 0; x < u->w; x++) {
                u32 how = m[x >> c->side], g = p[x] >> 8, r = (p[x] >> 16) + (u32)moved(how, g), b = p[x] + (u32)moved(how >> 8, g);
                b += (u32)moved(how >> 16, r);
                p[x] = (p[x] & 0xFF00FF00u) | (r & 255) << 16 | (b & 255);
            }
        } else {
            const u32 *f = u->from + (size_t)y * (size_t)c->w;
            int per = c->side, wide = 8 >> per;
            for (int x = 0; x < u->w; x++) p[x] = c->data[f[x >> per] >> (8 + (x & ((1 << per) - 1)) * wide) & ((1u << wide) - 1)];
        }
    }
}

static bool whole(Bits *b, int w, int h, u32 *px)
{
    Change c[4];
    int n = 0, now = w, done = 0;
    bool ok = true;
    while (ok && bits_get(b, 1)) {
        int kind = (int)bits_get(b, 2);
        if (n == 4 || (done & 1 << kind)) { ok = false; break; }
        done |= 1 << kind;
        Change *t = &c[n++];
        *t = (Change){ .kind = kind };
        if (kind < 2) {
            t->side = (int)bits_get(b, 3) + 2;
            t->w = (now + (1 << t->side) - 1) >> t->side;
            int th = (h + (1 << t->side) - 1) >> t->side;
            t->data = mem_alloc((size_t)t->w * (size_t)th * 4);
            ok = pixels(b, t->w, th, t->data, false);
        } else if (kind == 3) {
            t->colors = (int)bits_get(b, 8) + 1;
            t->side = t->colors <= 2 ? 3 : t->colors <= 4 ? 2 : t->colors <= 16 ? 1 : 0;
            t->data = mem_alloc(256 * 4);           /* those that are not there are transparent */
            ok = pixels(b, t->colors, 1, t->data, false);
            for (int i = 1; i < t->colors; i++) t->data[i] = add(t->data[i], t->data[i - 1]);
            now = t->w = (w + (1 << t->side) - 1) >> t->side;
        }
    }
    u32 *small = NULL;
    /* fewer pixels than there are: they are read apart and then spread */
    if (ok && (done & 8)) ok = (small = malloc((size_t)now * (size_t)h * 4)) != NULL;
    ok = ok && !b->over && pixels(b, now, h, small ? small : px, true);
    while (n-- > 0) {
        if (ok && c[n].kind == 0) guessed(&c[n], small ? small : px, now, h);
        else if (ok) {
            Undo u = { &c[n], small && c[n].kind != 3 ? small : px, small, c[n].kind == 3 ? w : now, h };
            jobs_for((h + ROWS - 1) / ROWS, rows, &u);
            if (c[n].kind == 3) { free(small); small = NULL; now = w; }
        }
        mem_free(c[n].data);
    }
    free(small);
    return ok;
}

bool vp8l_size(const u8 *p, size_t n, int *w, int *h)
{
    if (n < 5 || p[0] != 0x2F || p[4] >> 5) return false;
    u32 v = (u32)p[1] | (u32)p[2] << 8 | (u32)p[3] << 16 | (u32)p[4] << 24;
    *w = (int)(v & 0x3FFF) + 1;
    *h = (int)(v >> 14 & 0x3FFF) + 1;
    return true;
}

bool vp8l_read_bare(const u8 *p, size_t n, int w, int h, u32 *px)
{
    Bits b = { .p = p, .end = p + n };
    return whole(&b, w, h, px);
}

bool vp8l_read(const u8 *p, size_t n, u32 *px, int stride, bool *alpha)
{
    int w, h;
    if (!vp8l_size(p, n, &w, &h)) return false;
    *alpha = p[4] >> 4 & 1;
    u32 *own = stride == w ? px : malloc((size_t)w * (size_t)h * 4);
    bool ok = own && vp8l_read_bare(p + 5, n - 5, w, h, own);
    if (ok && !*alpha) for (size_t i = 0; i < (size_t)w * (size_t)h; i++) own[i] |= 0xFF000000u;
    if (own != px) {
        for (int y = 0; ok && y < h; y++) memcpy(px + (size_t)y * (size_t)stride, own + (size_t)y * (size_t)w, (size_t)w * 4);
        free(own);
    }
    return ok;
}
