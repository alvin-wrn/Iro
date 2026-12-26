/* What can be pointed at on the canvas, for the magnet and for tying things: guides, their key
   places, and the references that are seen, of the canvas and of its layers. */
#ifndef IRO_CANVAS_AIMS_H
#define IRO_CANVAS_AIMS_H

#include "canvas/view.h"

/* x, y: where it is; of a line or a curve g says all of it, and holds nothing. */
typedef struct { End end; bool line, ref; int group; double x, y; Guide g; double ends[2][2]; } Aim;       /* ends: of a line of the references */
typedef VEC(Aim) Aims;

/* guides, refs: those are wanted. The list is that of the last call, and is of the canvas while it lives. */
const Aims *aims_of(const Canvas *c, double aspect, bool guides, bool refs);
/* The one under the pointer, of those that are good or of all: points go before lines.
   The sides and the corners of the canvas and of its layers are there although nobody sees their references. False when there is none. */
bool aims_at(const Canvas *c, double aspect, float reach, bool (*good)(const Canvas *c, const Aim *a), Aim *out);
/* Where that is now. False when it is not there. */
bool aims_find(const Canvas *c, double aspect, const End *e, Aim *out);

#define REFS_COLOR 0xFFB79CE6u          /* far from that of guides */
void aims_draw(const Canvas *c, double aspect);         /* the references that are seen */
void aims_mark(const Aim *a, double aspect, u32 color); /* one of them, plainly */

#endif
