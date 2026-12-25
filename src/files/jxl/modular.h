/* The exact half of JPEG XL: whole numbers guessed from those around by a tree of
   questions. The other half uses it too, for what it cannot afford to lose. */
#ifndef IRO_FILES_JXL_MODULAR_H
#define IRO_FILES_JXL_MODULAR_H

#include "files/jxl/codes.h"

typedef struct { int w, h, hs, vs; i32 *px; } Channel;          /* hs, vs: how many times it is halved; -1: a palette */
typedef struct { int side, over, under; } Turning;

/* A question, or an answer when about < 0. */
typedef struct { int about, than, more, less; int guess, context; i32 plus; u32 times; } Node;
typedef struct { Node *v; int n; Codes codes; } Tree;

typedef struct { int kind, first, count, how, colors, deltas, guess, steps; struct { bool across, here; int first, count; } step[64]; } Change;

typedef struct {
    Channel *v;
    int n, cap, meta, bits;             /* meta: the first ones are not pixels */
    Change *change;
    int changes;
} Planes;

bool guide_tree_read(Bits *b, Tree *t);
void guide_tree_free(Tree *t);

bool planes_add(Planes *p, int w, int h, int hs, int vs);       /* false: no room */
void planes_free(Planes *p);
/* Reads what fits in `most` pixels a side; the rest is left for each zone. whole: the
   tree of the picture, or NULL. id: which part this is. */
bool planes_read(Planes *p, Bits *b, const Tree *whole, int id, int most);
bool planes_undo(Planes *p);

#endif
