/* What ties guides, layers and the origin of a canvas together: this far from each other,
   at that angle, touching. What moves one moves the others, so that it stays true.

   Between lines, circles and points. A guide is a line, a circle or a curve, which only knows of tangents; the origin is a point,
   and for angles the horizontal; a layer is the point of it that was chosen, which moves with
   it and does not depend on what is painted. Layers never change size, nor circles. */
#ifndef IRO_DOC_RELATION_H
#define IRO_DOC_RELATION_H

#include "core/base.h"

typedef enum { END_ORIGIN, END_GUIDE, END_LAYER, END_KINDS } EndKind;
typedef struct {
    EndKind kind;
    u32 id;                             /* of the guide or the layer */
    double x, y;                        /* of a layer: which point of it, in pixels of the canvas */
} End;

typedef enum {
    REL_DISTANCE,                       /* between two lines, it also keeps them parallel */
    REL_ANGLE,
    REL_PARALLEL,                       /* two circles: with the same middle */
    REL_SQUARE,                         /* a line and a circle: through its middle */
    REL_TANGENT,
    REL_KINDS
} RelationKind;
extern const char *const relation_ids[REL_KINDS];
typedef enum { ALONG_LINE, ALONG_X, ALONG_Y, ALONG_KINDS } Along;       /* how the distance between two points is taken */

typedef struct {
    u32 id;
    RelationKind kind;
    Along along;
    End a, b;
    double value;                       /* pixels, never negative; or degrees from a to b, 0 to 180 */
    bool inside;                        /* of two circles that touch: one is in the other */
} Relation;

struct Canvas;
/* Makes it whole with what is there now: the value if it is not finite, how circles touch,
   and a distance between lines that are not parallel is their angle. False when it makes no
   sense between those two. */
bool relation_tidy(const struct Canvas *c, double aspect, Relation *r);
/* What it measures now, whatever it should. False when something is missing. */
bool relation_measure(const struct Canvas *c, double aspect, const Relation *r, double *value);
bool relation_same(const Relation *a, const Relation *b);       /* they tie the same in the same way */
static inline bool relation_has(const Relation *r, EndKind kind, u32 id) { return (r->a.kind == kind && r->a.id == id) || (r->b.kind == kind && r->b.id == id); }
/* Where to draw it: the two ends of what is measured, or the place it is about twice. */
bool relation_place(const struct Canvas *c, double aspect, const Relation *r, double at[2][2]);

/* The layer whose place decides that of this one: itself, or the one it goes with. */
u32 relation_root(const struct Canvas *c, u32 layer);

/* Everything that goes with a layer has to go this way: x' = m[0] x + m[1] y + m[2]... */
typedef struct { u32 layer; double m[6]; bool turns; } LayerMove;
typedef VEC(LayerMove) LayerMoves;
/* Moves guides and points of layers until all relations are true, as little as possible. Those
   in `held` move only when there is no other way. `was`: the canvas before, that says on which
   side of each other things are. False, and nothing changed, when it cannot be. */
bool relations_solve(struct Canvas *c, const struct Canvas *was, double aspect, const End *held, int n, LayerMoves *moves);
/* Those layers, one bool for each, went there: so do their guides and their points. */
void relations_carry(struct Canvas *c, const bool *which, const double m[6], double aspect);
/* Those that cannot be true together with this one. Returns how many. */
int relations_against(const struct Canvas *c, const struct Canvas *was, double aspect, u32 id, u32 *out, int most);
/* All of the canvas went somewhere else, and with it the values. */
void relations_measure(struct Canvas *c, double aspect);

#endif
