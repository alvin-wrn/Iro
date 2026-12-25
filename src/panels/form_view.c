#include "panels/form_view.h"
#include "gfx/raster.h"

#define MOST 96

typedef struct { u32 id, tex, epoch, rev, used, color; int w, h; float x, y, size; Form *of; } Kept;
static VEC(Kept) kept;
static u32 now;

/* A letter may be seen at once in several sizes. */
static Kept *find(u32 id, int w, int h)
{
    int oldest = 0;
    for (int i = 0; i < kept.n; i++) {
        if (kept.v[i].id == id && kept.v[i].w == w && kept.v[i].h == h) return &kept.v[i];
        if (kept.v[i].used < kept.v[oldest].used) oldest = i;
    }
    Kept n = { .id = id, .w = w, .h = h };
    if (kept.n < MOST) { vec_push(&kept, n); return &kept.v[kept.n - 1]; }
    texture_free(kept.v[oldest].tex);
    form_free(kept.v[oldest].of);
    kept.v[oldest] = n;
    return &kept.v[oldest];
}

void form_draw(Rect r, const Form *f, float x, float y, float size, u32 color)
{
    r = (Rect){ floorf(r.x0), floorf(r.y0), floorf(r.x1), floorf(r.y1) };
    int w = (int)rect_w(r), h = (int)rect_h(r);
    if (w < 1 || h < 1 || !f->nodes || rect_empty(rect_and(r, clip_now()))) return;
    Kept *k = find(f->id, w, h);
    k->used = ++now;
    x -= r.x0;
    y -= r.y0;
    if (!k->tex || k->epoch != texture_epoch() || k->x != x || k->y != y || k->size != size || k->color != color || !k->of || !form_same(k->of, f)) {
        Path p = { 0 };
        path_reset(&p, .1f / size);
        form_outline(f, &p);
        u8 *mask = mem_alloc((size_t)w * (size_t)h);
        raster_fill(&p, size, size, x, y, (Mask){ mask, w, h, w });
        path_free(&p);
        u32 *px = mem_alloc((size_t)w * (size_t)h * sizeof *px);
        for (int i = 0; i < w * h; i++) {
            u32 a = mask[i] * (color >> 24) / 255, v = a << 24;
            for (int c = 0; c < 3; c++) v |= ((color >> 8 * c & 255) * a + 127) / 255 << 8 * c;
            px[i] = v;
        }
        if (!k->tex) k->tex = texture_new();
        texture_set(k->tex, w, h, 1, px);
        mem_free(px);
        mem_free(mask);
        Form *of = form_new(f);
        form_free(k->of);
        k->of = of;
        k->rev++;
        k->epoch = texture_epoch();
        k->x = x; k->y = y; k->size = size; k->color = color;
    }
    draw_image(r, (Rect){ 0, 0, 1, 1 }, k->tex, k->rev, true);
}
