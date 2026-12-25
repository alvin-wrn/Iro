#include "panels/thumbs.h"
#include "doc/paint.h"

#define MOST 192

typedef struct { u32 id, tex, epoch, used; LONG rev; } Kept;
static VEC(Kept) kept;
static u32 now;

static Kept *find(u32 id)
{
    int oldest = 0;
    for (int i = 0; i < kept.n; i++) {
        if (kept.v[i].id == id) return &kept.v[i];
        if (kept.v[i].used < kept.v[oldest].used) oldest = i;
    }
    Kept n = { .id = id };
    if (kept.n < MOST) { vec_push(&kept, n); return &kept.v[kept.n - 1]; }
    texture_free(kept.v[oldest].tex);
    kept.v[oldest] = n;
    return &kept.v[oldest];
}

void thumb_draw(Rect r, u32 id, Thumb *t, int w, int h, u32 paper)
{
    Kept *k = find(id);
    int tw, th;
    thumb_size(w, h, &tw, &th);
    k->used = ++now;
    if (!t->want) InterlockedExchange(&t->want, 1);
    if (t->rev != t->made) paint_show();
    if (t->made && (!k->tex || k->rev != t->made || k->epoch != texture_epoch())) {
        if (!TryAcquireSRWLockShared(&t->lock)) ui_wake_after(.003);
        else {
            if (!k->tex) k->tex = texture_new();
            texture_set(k->tex, tw, th, 1, t->px);
            k->rev = t->made;
            k->epoch = texture_epoch();
            ReleaseSRWLockShared(&t->lock);
        }
    }
    float s = fmin2(rect_w(r) / (float)tw, rect_h(r) / (float)th), pw = fmax2(2, floorf((float)tw * s)), ph = fmax2(2, floorf((float)th * s));
    Rect p = rect(floorf((r.x0 + r.x1 - pw) / 2), floorf((r.y0 + r.y1 - ph) / 2), pw, ph);
    if (paper) draw_rect(p, 0, paper); else draw_checker(p, dp(4));
    if (k->tex) draw_image(p, (Rect){ 0, 0, 1, 1 }, k->tex, (u32)k->rev, false);
}

void thumbs_rest(bool layers)
{
    const Project *p = project_current();
    for (int i = 0; p && i < p->canvas.n; i++) {
        const Canvas *c = p->canvas.v[i];
        if (!layers) InterlockedExchange(&c->surface->thumb.want, 0);
        else for (int k = 0; k < c->layer.n; k++) {
            InterlockedExchange(&c->layer.v[k].store->thumb.want, 0);
            if (c->layer.v[k].mask) InterlockedExchange(&c->layer.v[k].mask->thumb.want, 0);
        }
    }
}
