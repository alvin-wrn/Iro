#include "render/render.h"

static VEC(Texture) all;

static size_t pixels(int w, int h, int levels)
{
    size_t n = 0;
    for (int i = 0; i < levels; i++) n += (size_t)imax(1, w >> i) * (size_t)imax(1, h >> i);
    return n;
}

u32 texture_new(void)
{
    if (!all.n) vec_push(&all, ((Texture){ 0 }));
    for (int i = 1; i < all.n; i++) if (!all.v[i].used) { all.v[i].used = true; return (u32)i; }
    vec_push(&all, ((Texture){ .used = true }));
    return (u32)all.n - 1;
}

void texture_free(u32 id)
{
    if (!id || (int)id >= all.n) return;
    mem_free(all.v[id].px);
    all.v[id] = (Texture){ .rev = all.v[id].rev + 1 };
}

void texture_set(u32 id, int w, int h, int levels, const u32 *px)
{
    if (!id || (int)id >= all.n) return;
    Texture *t = &all.v[id];
    size_t n = pixels(w, h, levels) * sizeof *px;
    if (t->w != w || t->h != h || t->levels != levels || !t->px) t->px = mem_realloc(t->px, n);
    memcpy(t->px, px, n);
    t->w = w;
    t->h = h;
    t->levels = levels;
    t->rev++;
}

const Texture *texture_get(u32 id) { return id && (int)id < all.n && all.v[id].used ? &all.v[id] : NULL; }
int texture_count(void) { return imax(0, all.n - 1); }

void texture_drop_pixels(u32 id)
{
    mem_free(all.v[id].px);
    all.v[id].px = NULL;
}

static u32 epoch;
u32 texture_epoch(void) { return epoch; }
void texture_new_epoch(void) { epoch++; }
