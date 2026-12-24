#include "doc/document.h"

static Doc *current;

Doc *doc_new(int w, int h, u32 paper)
{
    Doc *d = mem_alloc(sizeof *d);
    static u32 next;
    d->id = ++next;
    d->w = w;
    d->h = h;
    d->tw = (w + TILE - 1) / TILE;
    d->th = (h + TILE - 1) / TILE;
    d->paper = paper;
    d->tiles = mem_alloc((size_t)d->tw * (size_t)d->th * sizeof *d->tiles);
    for (int i = 0; i < d->tw * d->th; i++) InitializeSRWLock(&d->tiles[i].lock);
    return d;
}

void doc_free(Doc *d)
{
    if (!d) return;
    for (int i = 0; i < d->tw * d->th; i++) free(d->tiles[i].px);
    mem_free(d->tiles);
    mem_free(d);
}

u32 *tile_alloc(u32 paper)
{
    u32 *px = calloc(TILE_PIXELS, sizeof *px);
    if (px && paper) for (int i = 0; i < TILE_PIXELS; i++) px[i] = paper;
    return px;
}

void tile_make_levels(u32 *px)
{
    for (int n = TILE; n > 1; n /= 2) {
        u32 *to = px + n * n;
        for (int y = 0; y < n / 2; y++)
            for (int x = 0; x < n / 2; x++) {
                const u32 *a = px + (y * 2) * n + x * 2, *b = a + n;
                u32 rb = (a[0] & 0xFF00FF) + (a[1] & 0xFF00FF) + (b[0] & 0xFF00FF) + (b[1] & 0xFF00FF) + 0x20002;
                u32 ag = (a[0] >> 8 & 0xFF00FF) + (a[1] >> 8 & 0xFF00FF) + (b[0] >> 8 & 0xFF00FF) + (b[1] >> 8 & 0xFF00FF) + 0x20002;
                to[y * (n / 2) + x] = (rb >> 2 & 0xFF00FF) | (ag << 6 & 0xFF00FF00);
            }
        px = to;
    }
}

Doc *doc_current(void) { return current; }
void doc_set_current(Doc *d) { current = d; }

bool doc_pick(const Doc *d, int x, int y, u32 *argb)
{
    if (x < 0 || y < 0 || x >= d->w || y >= d->h) return false;
    Tile *t = doc_tile(d, x / TILE, y / TILE);
    if (!TryAcquireSRWLockShared(&t->lock)) return false;
    u32 c = t->px ? t->px[(y % TILE) * TILE + x % TILE] : d->paper, a = c >> 24;
    ReleaseSRWLockShared(&t->lock);
    if (a && a < 255)
        for (int sh = 0; sh < 24; sh += 8) c = (c & ~(255u << sh)) | (u32)imin(255, (int)(((c >> sh & 255) * 255 + a / 2) / a)) << sh;
    *argb = c;
    return true;
}
