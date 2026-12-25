/* How the things of a canvas are arranged: layers, guides, and the groups they are in.

   They go as they are seen in a list, the top one first, and right after each one what is
   inside it. A guide inside a layer is one that goes with it. The order of the layers in the
   canvas is always that of here. All of this takes a time in proportion to how many there are,
   not to their square: hundreds of layers are nothing special. */
#ifndef IRO_DOC_NEST_H
#define IRO_DOC_NEST_H

#include "core/base.h"

typedef enum { NEST_LAYER, NEST_GUIDE, NEST_GROUP } NestKind;
/* up: the group or the layer it is in, or 0. Ids of different things are never the same. */
typedef struct { NestKind kind; u32 id, up; int depth; } Nested;
/* What is hidden or locked in a group is all of it. */
typedef struct { u32 id; char name[64]; bool hidden, locked, folded; } Group;

struct Canvas;
int nest_find(const struct Canvas *c, u32 id);          /* -1 when it is not there */
int nest_end(const struct Canvas *c, int i);            /* the first one after all that is inside it */
int canvas_find_group(const struct Canvas *c, u32 id);

/* After any change: those that are new have a place, those that are gone do not, each one is
   after what it is in, and layers go in order and know whether a group hides them. The other
   functions leave it to be called once, after them. */
void nest_arrange(struct Canvas *c);

/* To inside `up`, or to nothing with 0, over the one called `before`, or under all with 0. False when one of them cannot be there. */
bool nest_move(struct Canvas *c, const u32 *id, int n, u32 up, u32 before);
/* Next to another one, in the same place: over it, or under it and what is inside it. */
bool nest_beside(struct Canvas *c, u32 id, u32 other, bool over);
/* A new group where the first of them is, with all of them; empty, on top. */
bool nest_group(struct Canvas *c, u32 group, const char *name, const u32 *id, int n);
void nest_ungroup(struct Canvas *c, u32 group);         /* what was in it stays where it was */

#endif
