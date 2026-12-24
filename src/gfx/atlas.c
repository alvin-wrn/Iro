#include "gfx/atlas.h"

#define WIDTH 1024
#define MAX_HEIGHT 4096

static u8 *px;
static int height;
static int shelf_x, shelf_y, shelf_h;
static AtlasItem *table;        /* open addressing; key 0 = free */
static int slots, used;
static u32 generation;
static int dirty0 = 1 << 30, dirty1;

static u32 hash(u64 k)
{
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return (u32)k;
}

static AtlasItem *slot(AtlasItem *t, int n, u64 key)
{
    u32 i = hash(key) & (u32)(n - 1);
    while (t[i].key && t[i].key != key) i = (i + 1) & (u32)(n - 1);
    return &t[i];
}

const AtlasItem *atlas_find(u64 key)
{
    if (!slots) return NULL;
    AtlasItem *e = slot(table, slots, key);
    return e->key ? e : NULL;
}

static void reset(void)
{
    memset(px, 0, (size_t)WIDTH * (size_t)height);
    memset(table, 0, (size_t)slots * sizeof *table);
    used = shelf_x = shelf_y = shelf_h = 0;
    generation++;
    atlas_mark_all_dirty();
}

static void grow_table(void)
{
    int n = slots ? slots * 2 : 1024;
    AtlasItem *t = mem_alloc((size_t)n * sizeof *t);
    for (int i = 0; i < slots; i++) if (table[i].key) *slot(t, n, table[i].key) = table[i];
    mem_free(table);
    table = t;
    slots = n;
}

AtlasItem *atlas_add(u64 key, int w, int h, u8 **out)
{
    w = iclamp(w, 0, WIDTH - 1);
    h = iclamp(h, 0, 1024);
    if ((used + 1) * 2 > slots) grow_table();
    if (shelf_x + w + 1 > WIDTH) {
        shelf_y += shelf_h + 1;
        shelf_x = shelf_h = 0;
    }
    while (shelf_y + h + 1 > height) {
        if (height >= MAX_HEIGHT) { reset(); break; }
        int n = height ? height * 2 : 512;
        px = mem_realloc(px, (size_t)WIDTH * (size_t)n);
        memset(px + (size_t)WIDTH * (size_t)height, 0, (size_t)WIDTH * (size_t)(n - height));
        height = n;
        atlas_mark_all_dirty();
    }
    AtlasItem *e = slot(table, slots, key);
    *e = (AtlasItem){ key, shelf_x, shelf_y, w, h, 0, 0 };
    used++;
    *out = px + (size_t)shelf_y * WIDTH + shelf_x;
    dirty0 = imin(dirty0, shelf_y);
    dirty1 = imax(dirty1, shelf_y + h);
    shelf_x += w + 1;
    shelf_h = imax(shelf_h, h);
    return e;
}

const u8 *atlas_pixels(void) { return px; }
int atlas_width(void) { return WIDTH; }
int atlas_height(void) { return height; }
u32 atlas_generation(void) { return generation; }

bool atlas_take_dirty(int *y0, int *y1)
{
    if (dirty0 >= dirty1) return false;
    *y0 = dirty0;
    *y1 = dirty1;
    dirty0 = 1 << 30;
    dirty1 = 0;
    return true;
}

void atlas_mark_all_dirty(void)
{
    dirty0 = 0;
    dirty1 = height;
}
