/* How much of each pixel counts, from 0 to 255: what is selected in a canvas, and the
   mask of a layer. In tiles, as pixels are, and one that is all the same takes no room. */
#ifndef IRO_DOC_COVER_H
#define IRO_DOC_COVER_H

#include "doc/thumb.h"

typedef struct { volatile long refs; u8 v[256 * 256]; } CoverTile;
extern CoverTile cover_full;            /* all 255; NULL is all 0 */
typedef struct {
    volatile long refs;
    int x0, y0, w, h;                   /* in tiles */
    u8 outside;                         /* 0 or 255: past them */
    CoverTile **at;
    Thumb thumb;
} Cover;

Cover *cover_new(int x0, int y0, int w, int h, bool full);     /* full: inside and outside */
Cover *cover_ref(Cover *c);             /* both accept NULL */
void cover_free(Cover *c);
Cover *cover_copy(const Cover *c);      /* shares the tiles */

/* Each tile is made by fn, from several threads. It returns 0 or 255 when all of it is that,
   and otherwise -1 and has filled v. */
typedef int (*CoverFn)(u8 *v, int tx, int ty, void *ctx);
Cover *cover_make(int x0, int y0, int w, int h, bool outside, CoverFn fn, void *ctx);

const u8 *cover_tile(const Cover *c, int tx, int ty);          /* never NULL */
u8 *cover_own(Cover *c, int i);         /* of the tile i, to be written; NULL when there is no memory */
bool cover_none(const Cover *c, int tx, int ty);               /* is there nothing in that tile? */
int cover_at(const Cover *c, int x, int y);
bool cover_bounds(const Cover *c, int box[4]);                  /* of what is more than 0; false when nothing is */
Cover *cover_not(const Cover *c);
u64 cover_bytes(const Cover *c);
/* n pixels, premultiplied, as much of each as k says. */
void cover_row(u32 *out, const u32 *px, const u8 *k, int n);
/* After that affine (as in transform.h), over a canvas of tw by th tiles. NULL gives NULL. */
Cover *cover_move(const Cover *c, const double m[static 9], bool smooth, int tw, int th);

#endif
