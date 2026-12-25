/* The references of a layer, and those of the canvas: its corners, its sides, its middle, the
   lines through it and its diagonals, that others can be tied to and pulled by.

   Those of a layer come from what is painted on it: the lowest pixel that can be seen, the one
   most to the left... as they are seen when it is not turned. So a picture that was turned has
   its corners in its corners. Which corner is the lower left one is as it is seen: a layer
   never counts as turned more than 45 degrees. */
#ifndef IRO_DOC_REFS_H
#define IRO_DOC_REFS_H

#include "doc/document.h"

/* Which ones are seen. */
enum { REFS_CORNERS = 1, REFS_MIDDLES = 2, REFS_CENTER = 4, REFS_SIDES = 8, REFS_AXES = 16, REFS_DIAGONALS = 32, REFS_ALL = 63 };
#define REF_GROUPS 6
extern const char *const ref_ids[REF_GROUPS];
int refs_group(int spot);               /* which of them that spot is in, from 0 */

/* A box that is turned around the corner of the canvas and then moved. */
typedef struct { double x0, y0, x1, y1, c, s, ox, oy; } RefFrame;

double refs_angle(const Canvas *c, const Layer *l);     /* degrees, clockwise, from -45 to 45 */
double refs_turned(double angle, const double m[6]);    /* the one it has once it went there */
int refs_turn(int spot, double angle, const double m[6]);      /* and what that spot is called then */

void refs_canvas(const Canvas *c, RefFrame *f);
/* False when nothing is seen of it. Only from the paint thread, or of a project that nobody paints on. */
bool refs_layer(const Canvas *c, const Layer *l, RefFrame *f);
/* From the interface: what is known, that may be of a moment ago; what is not known is asked for, and the canvas is seen again then. */
bool refs_known(const Canvas *c, const Layer *l, RefFrame *f);

bool refs_is_line(int spot);
/* Where it is; of a line, its middle, and then angle is its direction as those of guides. */
void refs_place(const RefFrame *f, double aspect, int spot, double *x, double *y, double *angle);
void refs_ends(const RefFrame *f, int spot, double at[2][2]);      /* of a line */

#endif
