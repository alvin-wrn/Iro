/* Only the tiles in view have a texture, only those that changed are sent again,
   and the paint thread keeps no others put together. */
#include "canvas/picture.h"
#include "doc/paint.h"

typedef struct { u32 tex; LONG rev; u32 epoch; bool paper; } Shown;

static Surface *surface;                /* the one the textures are of */
static Shown *shown;
static int nshown;

void picture_forget(void)
{
    for (int i = 0; i < nshown; i++) texture_free(shown[i].tex);
    mem_free(shown);
    surface_free(surface);
    shown = NULL;
    surface = NULL;
    nshown = 0;
}

static void follow(const Canvas *c)
{
    if (c->surface == surface) return;
    picture_forget();
    surface = surface_ref(c->surface);
    nshown = surface->n;
    shown = mem_alloc((size_t)nshown * sizeof *shown);
}

/* False if the tile is being written at this moment. */
static bool refresh(Tile *t, Shown *s)
{
    bool ready = s->tex || s->paper;
    if (ready && s->rev == t->made && (s->paper || s->epoch == texture_epoch())) return true;
    if (!TryAcquireSRWLockShared(&t->lock)) return false;
    if (t->px) {
        if (!s->tex) s->tex = texture_new();
        texture_set(s->tex, TILE, TILE, TILE_LEVELS, t->px);
        s->epoch = texture_epoch();
        s->paper = false;
        s->rev = t->made;
    } else if (t->made == t->rev) {
        texture_free(s->tex);
        *s = (Shown){ .rev = t->made, .paper = true };
    }                                   /* else: not made yet; the paint thread will tell */
    ReleaseSRWLockShared(&t->lock);
    return true;
}

void picture_draw(const Canvas *c)
{
    const View *v = &view_now;
    follow(c);
    Rect page = { view_x(0), view_y(0), view_x(c->w), view_y(c->h) };
    page.x1 = fmax2(page.x0 + 1, floorf(page.x1 + .5f));
    page.y1 = fmax2(page.y0 + 1, floorf(page.y1 + .5f));
    draw_shadow(page, 0, dp(10));
    if (c->paper) draw_rect(page, 0, c->paper); else draw_checker(page, dp(8));
    clip_push(page);
    Rect see = rect_and(page, v->box);
    float step = TILE * v->zoom, wide = step * v->ax;
    int x0 = 0, x1 = -1, y0 = 0, y1 = -1;
    if (!rect_empty(see)) {
        x0 = imax(0, (int)floorf((see.x0 - page.x0) / wide));
        x1 = imin(c->tw - 1, (int)floorf((see.x1 - page.x0) / wide));
        y0 = imax(0, (int)floorf((see.y0 - page.y0) / step));
        y1 = imin(c->th - 1, (int)floorf((see.y1 - page.y0) / step));
    }
    bool late = false, ask = false;
    for (int i = 0; i < nshown; i++) {
        int x = i % c->tw, y = i / c->tw;
        Tile *t = &c->surface->tiles[i];
        Shown *s = &shown[i];
        if (x < x0 || x > x1 || y < y0 || y > y1) {
            if (t->want) { InterlockedExchange(&t->want, 0); ask = true; }
            /* a texture stays while it is likely to come back at once */
            if ((s->tex || s->paper) && (x < x0 - 1 || x > x1 + 1 || y < y0 - 1 || y > y1 + 1)) { texture_free(s->tex); *s = (Shown){ 0 }; }
            continue;
        }
        if (!t->want) InterlockedExchange(&t->want, 1);
        ask |= t->rev != t->made;
        late |= !refresh(t, s);
        /* whole pixels, shared by neighbours, so that no seam shows */
        Rect r = { floorf(page.x0 + (float)x * wide + .5f), floorf(page.y0 + (float)y * step + .5f),
                   floorf(page.x0 + (float)(x + 1) * wide + .5f), floorf(page.y0 + (float)(y + 1) * step + .5f) };
        /* and each pixel is taken from where it really falls: all at the same scale */
        float ex = page.x0 + (float)x * wide, ey = page.y0 + (float)y * step;
        Rect uv = { (r.x0 - ex) / wide, (r.y0 - ey) / step, (r.x1 - ex) / wide, (r.y1 - ey) / step };
        if (s->tex) draw_image(r, uv, s->tex, (u32)s->rev, v->zoom >= (v->ax == 1 ? 1 : 2));
    }
    clip_pop();
    if (ask) paint_show();
    if (late) ui_wake_after(.003);
}

bool picture_pick(const Canvas *c, int x, int y, u32 *rgb)
{
    if (x < 0 || y < 0 || x >= c->w || y >= c->h) return false;
    Tile *t = &c->surface->tiles[y / TILE * c->tw + x / TILE];
    u32 v = c->paper;
    if (!TryAcquireSRWLockShared(&t->lock)) return false;
    if (t->px) v = t->px[y % TILE * TILE + x % TILE];
    ReleaseSRWLockShared(&t->lock);
    u32 a = v >> 24, out = 0xFF000000u;
    if (!a) return false;
    for (int sh = 0; sh < 24; sh += 8) out |= (u32)imin(255, (int)(((v >> sh & 255) * 255 + a / 2) / a)) << sh;
    *rgb = out;
    return true;
}
