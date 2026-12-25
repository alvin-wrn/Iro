#include "doc/refs.h"
#include "doc/paint.h"
#include "doc/part.h"
#include "doc/transform.h"

#define RAD (3.14159265358979323846 / 180)

const char *const ref_ids[REF_GROUPS] = { "corners", "middles", "center", "sides", "axes", "diagonals" };

/* Where each one is, from -1 to 1 from the middle of the box; and where lines go. */
static const struct { signed char x, y, dx, dy; u8 group; } spots[SPOTS] = {
    { -1, -1, 0, 0, 0 }, { 0, -1, 0, 0, 1 }, { 1, -1, 0, 0, 0 },
    { -1, 0, 0, 0, 1 }, { 0, 0, 0, 0, 2 }, { 1, 0, 0, 0, 1 },
    { -1, 1, 0, 0, 0 }, { 0, 1, 0, 0, 1 }, { 1, 1, 0, 0, 0 },
    { -1, 0, 0, 1, 3 }, { 0, -1, 1, 0, 3 }, { 1, 0, 0, 1, 3 }, { 0, 1, 1, 0, 3 },
    { 0, 0, 0, 1, 4 }, { 0, 0, 1, 0, 4 }, { 0, 0, 1, 1, 5 }, { 0, 0, 1, -1, 5 },
};

int refs_group(int spot) { return spots[spot].group; }
bool refs_is_line(int spot) { return spot >= SPOT_LEFT; }

static double quarter(double a) { a = remainder(a, 90); return a <= -45 ? a + 90 : a; }

double refs_turned(double angle, const double m[6])
{
    double c = cos(angle * RAD), s = sin(angle * RAD), a = quarter(atan2(m[3] * c + m[4] * s, m[0] * c + m[1] * s) / RAD);
    return fabs(a) < 1e-9 ? 0 : a;
}

double refs_angle(const Canvas *c, const Layer *l)
{
    if (l->live.of) {
        int of = canvas_find_layer(c, l->live.of);
        return of < 0 || c->layer.v[of].live.of ? refs_turned(0, l->live.m) : refs_turned(refs_angle(c, &c->layer.v[of]), l->live.m);
    }
    if (!l->origin) return l->angle;
    return refs_turned(0, affine_near(l->origin->m, l->origin->w / 2., l->origin->h / 2.).m);
}

int refs_turn(int spot, double angle, const double m[6])
{
    if (spot < 0 || spot >= SPOTS) return spot;
    double c = cos(angle * RAD), s = sin(angle * RAD), to = refs_turned(angle, m), tc = cos(to * RAD), ts = sin(to * RAD);
    double u[2] = { m[0] * c + m[1] * s, m[3] * c + m[4] * s }, v[2] = { m[1] * c - m[0] * s, m[4] * c - m[3] * s };
    double lu = hypot(u[0], u[1]), lv = hypot(v[0], v[1]);
    if (!(lu > 0) || !(lv > 0)) return spot;
    /* its own two directions, among the new ones */
    int across[2] = { (int)lround((u[0] * tc + u[1] * ts) / lu), (int)lround((u[1] * tc - u[0] * ts) / lu) };
    int down[2] = { (int)lround((v[0] * tc + v[1] * ts) / lv), (int)lround((v[1] * tc - v[0] * ts) / lv) };
    int x = spots[spot].x * across[0] + spots[spot].y * down[0], y = spots[spot].x * across[1] + spots[spot].y * down[1];
    int dx = spots[spot].dx * across[0] + spots[spot].dy * down[0], dy = spots[spot].dx * across[1] + spots[spot].dy * down[1];
    for (int i = 0; i < SPOTS; i++)
        if (spots[i].group == spots[spot].group && spots[i].x == x && spots[i].y == y && ((spots[i].dx == dx && spots[i].dy == dy) || (spots[i].dx == -dx && spots[i].dy == -dy))) return i;
    return spot;
}

/* ---- what is there ---- */

void refs_canvas(const Canvas *c, RefFrame *f) { *f = (RefFrame){ 0, 0, c->w, c->h, 1, 0, 0, 0 }; }

static bool box_of(const Store *s, double co, double si, double b[4])
{
    int box[4];
    if (!si) {
        if (!store_bounds(s, box)) return false;
        for (int i = 0; i < 4; i++) b[i] = box[i];
        return true;
    }
    b[0] = b[1] = 1e300;
    b[2] = b[3] = -1e300;
#define TAKE(px, py, r) do { double u_ = (px) * co + (py) * si, v_ = (py) * co - (px) * si; b[0] = fmin(b[0], u_ - (r)); b[2] = fmax(b[2], u_ + (r)); b[1] = fmin(b[1], v_ - (r)); b[3] = fmax(b[3], v_ + (r)); } while (0)
    for (int i = 0; i < s->w * s->h; i++) {
        const Block *k = s->at[i];
        if (!k) continue;
        double ox = (s->x0 + i % s->w) * TILE, oy = (s->y0 + i / s->w) * TILE, was[4];
        memcpy(was, b, sizeof was);
        for (int q = 0; q < 4; q++) TAKE(ox + (q & 1) * TILE, oy + (q >> 1) * TILE, 0);
        bool in = !memcmp(was, b, sizeof was);
        memcpy(b, was, sizeof was);
        for (int y = 0; y < TILE && !in; y++) {         /* of each row only its ends can be the farthest */
            const u32 *p = k->px + y * TILE;
            int l = 0, r = TILE - 1;
            while (l < TILE && !(p[l] >> 24)) l++;
            if (l == TILE) continue;
            while (!(p[r] >> 24)) r--;
            TAKE(ox + l + .5, oy + y + .5, .5);
            TAKE(ox + r + .5, oy + y + .5, .5);
        }
    }
#undef TAKE
    return b[2] > b[0];
}

/* What was found of each layer, while its pixels are the same. */
typedef struct { u32 layer; LONG store, mask; double angle, b[4]; bool any, asked; } Seen;
static VEC(Seen) seen;
static SRWLOCK lock = SRWLOCK_INIT;

static LONG mask_of(const Layer *l) { const Cover *m = layer_mask(l); return m ? m->thumb.rev : 0; }

static bool fresh(const Seen *s, const Layer *l, double angle) { return s->store == l->store->thumb.rev && s->mask == mask_of(l) && s->angle == angle; }

static int find(u32 layer)
{
    for (int i = 0; i < seen.n; i++) if (seen.v[i].layer == layer) return i;
    return -1;
}

static bool give(const Seen *s, const Layer *l, RefFrame *f)
{
    *f = (RefFrame){ s->b[0], s->b[1], s->b[2], s->b[3], cos(s->angle * RAD), sin(s->angle * RAD), l->rest[0], l->rest[1] };
    return s->any;
}

bool refs_layer(const Canvas *c, const Layer *l, RefFrame *f)
{
    double angle = refs_angle(c, l);
    AcquireSRWLockShared(&lock);
    int i = find(l->id);
    bool known = i >= 0 && fresh(&seen.v[i], l, angle), any = known && give(&seen.v[i], l, f);
    ReleaseSRWLockShared(&lock);
    if (known) return any;
    Seen n = { .layer = l->id, .store = l->store->thumb.rev, .mask = mask_of(l), .angle = angle };
    const Cover *m = layer_mask(l);
    Store *cut = m ? part_take(l->store, m, false) : NULL;
    n.any = box_of(cut ? cut : l->store, cos(angle * RAD), angle ? sin(angle * RAD) : 0, n.b);
    store_free(cut);
    AcquireSRWLockExclusive(&lock);
    i = find(l->id);
    if (i < 0) { if (seen.n > 4096) seen.n = 0; i = seen.n; vec_push(&seen, n); }
    seen.v[i] = n;
    ReleaseSRWLockExclusive(&lock);
    return give(&n, l, f);
}

bool refs_known(const Canvas *c, const Layer *l, RefFrame *f)
{
    double angle = refs_angle(c, l);
    AcquireSRWLockExclusive(&lock);
    int i = find(l->id);
    bool any = i >= 0 && give(&seen.v[i], l, f), ask = false;
    if (i < 0) { vec_push(&seen, ((Seen){ .layer = l->id })); i = seen.n - 1; }
    if (!fresh(&seen.v[i], l, angle)) { ask = !seen.v[i].asked; seen.v[i].asked = true; }
    ReleaseSRWLockExclusive(&lock);
    if (ask) paint_refs(l->id);
    return any;
}

/* ---- each one ---- */

void refs_place(const RefFrame *f, double aspect, int spot, double *x, double *y, double *angle)
{
    double w = (f->x1 - f->x0) / 2, h = (f->y1 - f->y0) / 2, u = f->x0 + w + w * spots[spot].x, v = f->y0 + h + h * spots[spot].y;
    double du = w * spots[spot].dx, dv = h * spots[spot].dy;
    if (spots[spot].group != 5) { du = spots[spot].dx; dv = spots[spot].dy; }
    *x = u * f->c - v * f->s + f->ox;
    *y = u * f->s + v * f->c + f->oy;
    double a = refs_is_line(spot) ? atan2(-(du * f->s + dv * f->c), (du * f->c - dv * f->s) * aspect) / RAD : 0;
    if (fabs(a - floor(a / 90 + .5) * 90) < 1e-9) a = floor(a / 90 + .5) * 90;
    *angle = a < 0 ? a + 180 : a >= 180 ? a - 180 : a;
}

void refs_ends(const RefFrame *f, int spot, double at[2][2])
{
    double w = (f->x1 - f->x0) / 2, h = (f->y1 - f->y0) / 2;
    for (int i = 0; i < 2; i++) {
        int k = i ? 1 : -1;
        double u = f->x0 + w + w * (spots[spot].x + k * spots[spot].dx), v = f->y0 + h + h * (spots[spot].y + k * spots[spot].dy);
        at[i][0] = u * f->c - v * f->s + f->ox;
        at[i][1] = u * f->s + v * f->c + f->oy;
    }
}
