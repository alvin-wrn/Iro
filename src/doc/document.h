/* The picture being edited, in tiles that take memory only once they are painted. */
#ifndef IRO_DOC_DOCUMENT_H
#define IRO_DOC_DOCUMENT_H

#include "core/base.h"
#include "platform/win.h"

#define TILE 256
#define TILE_LEVELS 9                               /* 256, 128, ... 1 */
#define TILE_PIXELS (TILE * TILE * 4 / 3 + 1)       /* all the levels, one after another */

/* Pixels are premultiplied BGRA. The paint thread writes them holding the lock;
   the interface only tries it, and comes back later if it is taken. */
typedef struct {
    SRWLOCK lock;
    u32 *px;                /* NULL: all of it is paper */
    volatile LONG rev;
} Tile;

typedef struct {
    u32 id;                 /* never repeated */
    int w, h;               /* pixels */
    int tw, th;             /* tiles */
    u32 paper;              /* premultiplied; 0 = transparent */
    Tile *tiles;
} Doc;

Doc *doc_new(int w, int h, u32 paper);
void doc_free(Doc *d);
static inline Tile *doc_tile(const Doc *d, int x, int y) { return &d->tiles[y * d->tw + x]; }
u32 *tile_alloc(u32 paper);         /* NULL when there is no memory */
void tile_make_levels(u32 *px);

/* The document on the screen. Interface thread only; NULL when there is none. */
Doc *doc_current(void);
void doc_set_current(Doc *d);
/* False when the tile is being painted right now. */
bool doc_pick(const Doc *d, int x, int y, u32 *argb);

#endif
