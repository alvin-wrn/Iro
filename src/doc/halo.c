#include "doc/blend.h"
#include "doc/halo.h"

#define CLOSE 1e-3f                     /* closer than this, it is the same place */

const char *const halo_preset_ids[HALO_PRESETS] = { "shadow", "glow", "neon", "outline", "waves", "aurora" };

typedef struct { float length, y; Blend blend; Even even; int n; HaloPoint p[9]; } Preset;

static const Preset presets[HALO_PRESETS] = {
    { 24, 8, BLEND_NORMAL, EVEN_ALL, 3, { { 0, 0, 0x99000000 }, { .45f, 0, 0x3D000000 }, { 1, 0, 0x00000000 } } },
    { 48, 0, BLEND_SCREEN, EVEN_ALL, 3, { { 0, 0, 0xFFFFE6A8 }, { .4f, 0, 0x80FF9A4C }, { 1, 0, 0x00FF7A3C } } },
    { 64, 0, BLEND_ADD, EVEN_ALL, 4, { { 0, 0, 0xFFFFFFFF }, { .08f, 0, 0xFF7DF0FF }, { .3f, 0, 0x7000A8FF }, { 1, 0, 0x000040FF } } },
    { 4, 0, BLEND_NORMAL, EVEN_ALL, 1, { { 0, 0, 0xFFFFFFFF } } },
    { 80, 0, BLEND_NORMAL, EVEN_ALL, 7, { { 0, 0, 0xE0FFFFFF }, { .16f, 0, 0x10FFFFFF }, { .32f, 0, 0xB0FFFFFF }, { .48f, 0, 0x0CFFFFFF }, { .64f, 0, 0x70FFFFFF }, { .8f, 0, 0x08FFFFFF }, { 1, 0, 0x00FFFFFF } } },
    { 72, 0, BLEND_SCREEN, EVEN_NONE, 9, { { 0, 0, 0xFFB070FF }, { .45f, 0, 0xC0FF5A8C }, { -.45f, 0, 0xC030C8FF }, { 0, .5f, 0xC06CFFB4 }, { 0, -.45f, 0xA05A50FF },
        { 1, 0, 0x00FF5A8C }, { -1, 0, 0x0030C8FF }, { 0, 1, 0x006CFFB4 }, { 0, -1, 0x005A50FF } } },
};

Fx halo_preset(int i)
{
    const Preset *p = &presets[i];
    Fx f;
    memset(&f, 0, sizeof f);            /* it is compared byte by byte */
    f.kind = FX_HALO;
    for (int k = HALO_RIGHT; k <= HALO_DOWN; k++) f.v[k] = p->length;
    f.v[HALO_Y] = 0 - p->y;             /* never -0: it is compared byte by byte */
    f.v[HALO_BLEND] = (float)p->blend;
    f.v[HALO_SYMMETRY] = (float)p->even;
    f.v[HALO_TIPS] = f.v[HALO_HOLLOWS] = i ? 0 : 100;      /* a shadow, as light makes them */
    f.v[HALO_LIGHT] = 100;
    f.points = p->n;
    memcpy(f.point, p->p, (size_t)p->n * sizeof *p->p);
    return f;
}

void halo_dress(Fx *f, const Fx *like)
{
    Fx n = *like;
    n.off = f->off;
    n.v[HALO_ISLANDS] = f->v[HALO_ISLANDS];
    *f = n;
}

static bool sides(const Fx *f) { Even e = (Even)f->v[HALO_SYMMETRY]; return e == EVEN_BOTH || e == EVEN_SIDES; }
static bool updown(const Fx *f) { Even e = (Even)f->v[HALO_SYMMETRY]; return e == EVEN_BOTH || e == EVEN_UPDOWN; }

void halo_keep(const Fx *f, HaloPoint *p)
{
    if (!isfinite(p->x) || !isfinite(p->y)) p->x = p->y = 0;
    float r = hypotf(p->x, p->y);
    if (r > 1) { p->x /= r; p->y /= r; r = 1; }
    if ((Even)f->v[HALO_SYMMETRY] == EVEN_ALL) { p->x = r; p->y = 0; return; }
    if (sides(f)) p->x = fabsf(p->x);
    if (updown(f)) p->y = fabsf(p->y);
}

static bool there(const Fx *f, float x, float y)
{
    for (int i = 0; i < f->points; i++) if (fabsf(f->point[i].x - x) < CLOSE && fabsf(f->point[i].y - y) < CLOSE) return true;
    return false;
}

int halo_add(Fx *f, HaloPoint p)
{
    halo_keep(f, &p);
    if (f->points == HALO_POINTS || there(f, p.x, p.y)) return -1;
    f->point[f->points] = p;
    return f->points++;
}

void halo_remove(Fx *f, int i)
{
    memmove(f->point + i, f->point + i + 1, (size_t)(f->points - i - 1) * sizeof *f->point);
    f->points--;
}

void halo_set_even(Fx *f, Even to)
{
    Even from = (Even)f->v[HALO_SYMMETRY];
    if (from == to) return;
    Fx was = *f;
    f->v[HALO_SYMMETRY] = (float)to;
    f->points = 0;
    bool half_x = to == EVEN_BOTH || to == EVEN_SIDES, half_y = to == EVEN_BOTH || to == EVEN_UPDOWN;
    /* a ring becomes eight points, or fewer when so many do not fit */
    int turns = 8, own = half_x && half_y ? 3 : half_x || half_y ? 5 : 8;
    if (from == EVEN_ALL && was.points * own > HALO_POINTS) { turns = 4; own = half_x && half_y ? 2 : half_x || half_y ? 3 : 4; }
    for (int i = 0; i < was.points; i++) {
        const HaloPoint *p = &was.point[i];
        float at[8][2];
        int n = 1;
        if (from != EVEN_ALL) n = halo_copies(&was, i, at);
        else if (p->x < CLOSE) at[0][0] = at[0][1] = 0;
        else for (n = 0; n < turns; n++) {
            float a = (float)n * 2 * IRO_PI / (float)turns;
            at[n][0] = roundf(cosf(a) * p->x * 1e5f) / 1e5f;
            at[n][1] = roundf(sinf(a) * p->x * 1e5f) / 1e5f;
        }
        for (int k = 0; k < n; k++) {
            if ((half_x && at[k][0] < -CLOSE) || (half_y && at[k][1] < -CLOSE)) continue;
            halo_add(f, (HaloPoint){ at[k][0], at[k][1], p->color });
        }
    }
    if (!f->points && was.points) halo_add(f, was.point[0]);
    for (int k = HALO_RIGHT; k <= HALO_UP; k++) halo_length(f, k, f->v[k]);
}

int halo_copies(const Fx *f, int i, float at[4][2])
{
    const HaloPoint *p = &f->point[i];
    int n = 0;
    bool x = sides(f) && p->x > CLOSE, y = updown(f) && p->y > CLOSE;
    for (int k = 0; k < 4; k++) {
        if ((k & 1 && !x) || (k & 2 && !y)) continue;
        at[n][0] = k & 1 ? -p->x : p->x;
        at[n++][1] = k & 2 ? -p->y : p->y;
    }
    return n;
}

void halo_length(Fx *f, int side, float px)
{
    f->v[side] = px;
    bool x = side == HALO_RIGHT || side == HALO_LEFT;
    if ((Even)f->v[HALO_SYMMETRY] == EVEN_ALL) for (int k = HALO_RIGHT; k <= HALO_DOWN; k++) f->v[k] = px;
    else if (x && sides(f)) f->v[HALO_RIGHT] = f->v[HALO_LEFT] = px;
    else if (!x && updown(f)) f->v[HALO_UP] = f->v[HALO_DOWN] = px;
}
