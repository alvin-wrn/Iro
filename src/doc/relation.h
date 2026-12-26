/* What ties guides, layers and the origin of a canvas together: this far from each other,
   at that angle, touching. What moves one moves the others, so that it stays true.

   Between lines, circles and points. A guide is a line, a circle or a curve, or one of its key places, that is a
   point; the origin and the points of the canvas are points, and for angles the horizontal, and its sides are lines; a layer has the same places as the canvas, and they
   move with it and with what is painted on it. Circles never change size, and layers
   only when how long one of their sides is was said. */
#ifndef IRO_DOC_RELATION_H
#define IRO_DOC_RELATION_H

#include "core/base.h"

typedef enum { END_ORIGIN, END_GUIDE, END_LAYER, END_CANVAS, END_KINDS } EndKind;
/* What the canvas has, whatever is painted on it: nine points by rows, its sides, the lines through its middle
   and its diagonals. A layer has the same ones, of what is painted on it (refs.h). */
enum { SPOT_LEFT = 9, SPOT_TOP, SPOT_RIGHT, SPOT_BOTTOM, SPOT_UPRIGHT, SPOT_LEVEL, SPOT_DOWN, SPOT_UP, SPOTS };
extern const char *const spot_ids[SPOTS];
typedef struct {
    EndKind kind;
    u32 id;                             /* of the guide or the layer */
    int part;                           /* of a guide: which key place, or 0, all of it; of the canvas: which spot; of a layer: 1 + which spot,
                                           or 0, a point that only goes with it */
    double x, y;                        /* of a layer: where that is, in pixels of the canvas */
    double angle;                       /* and where it goes, if it is a line, as that of a guide */
} End;

typedef enum {
    REL_DISTANCE,                       /* between two lines, it also keeps them parallel */
    REL_ANGLE,
    REL_PARALLEL,                       /* two circles: with the same middle */
    REL_SQUARE,                         /* a line and a circle: through its middle */
    REL_TANGENT,
    REL_JOIN,                           /* a point on another one, on a line or on a circle; two lines: one goes on where the other is */
    REL_EQUAL,                          /* two lines, as long as each other */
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
    bool inside;                        /* of two circles that touch: one is in the other; of an angle: it is from b to a */
    double away;                        /* where its number is seen, in pixels: from what is measured, on that side; of an angle, how far
                                           the arc is from where they cross, and less than 0 on the other side of it. 0: wherever it fits */
} Relation;

struct Canvas;
void relation_spot(const struct Canvas *c, int spot, double *x, double *y);      /* of a side: its middle */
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

/* The dimension that says how long that line is, or NULL. */
const Relation *relation_length(const struct Canvas *c, u32 guide);

/* The two corners that say how long a side of a layer is, or the ends of a guide. False when that has no length. */
bool relation_ends(const struct Canvas *c, double aspect, const End *line, End *a, End *b);
/* Between two places of the same layer: it is as big as that says. */
static inline bool relation_sizes(const Relation *r) { return r->a.kind == END_LAYER && r->b.kind == END_LAYER && r->a.id == r->b.id; }

/* The layer whose place decides that of this one: itself, or the one it goes with. */
u32 relation_root(const struct Canvas *c, u32 layer);

/* Everything that goes with a layer has to go this way: x' = m[0] x + m[1] y + m[2]... */
typedef struct { u32 layer; double m[9]; bool turns; } LayerMove;
typedef VEC(LayerMove) LayerMoves;
/* Moves guides and points of layers until all relations are true, as little as possible. Those
   in `held` move only when there is no other way. `pin`, or NULL: that place of a guide has to end at its x and y,
   or at one of the two if it cannot be. `was`: the canvas before, that says on which
   side of each other things are. False, and nothing changed, when it cannot be. */
bool relations_solve(struct Canvas *c, const struct Canvas *was, double aspect, const End *held, int n, const End *pin, LayerMoves *moves);
/* Those layers, one bool for each, went there: so do their guides and their points. */
void relations_carry(struct Canvas *c, const bool *which, const double m[6], double aspect);
/* Those that cannot be true together with this one. Returns how many. */
int relations_against(struct Canvas *c, const struct Canvas *was, double aspect, u32 id, u32 *out, int most);
/* All of the canvas went somewhere else, and with it the values. */
void relations_measure(struct Canvas *c, double aspect);

#endif
