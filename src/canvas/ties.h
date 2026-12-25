/* What ties guides, layers and the origin, on the canvas: choosing two of them, and the
   dimensions that are drawn between them, which are changed with a double click. */
#ifndef IRO_CANVAS_TIES_H
#define IRO_CANVAS_TIES_H

#include "canvas/view.h"

typedef struct {
    End pick[2];                /* what is chosen; the first one stays when they are tied */
    int n;
    int way;                    /* between two points: how the distance is taken */
    int slot;                   /* the next one that is picked with the tool takes the place of this one; -1: none */
    bool relating;              /* that tool is in use: everything that ties is seen */
    u32 chosen;                 /* the relation */
} Ties;
enum { TIE_BOTH, TIE_X, TIE_Y, TIE_STRAIGHT, TIE_WAYS };         /* both: one distance sideways and one downwards, at once */
extern Ties ties;

typedef enum { ANGLE_DEGREES, ANGLE_RADIANS, ANGLE_GRADS, ANGLE_TURNS, ANGLE_UNITS } AngleUnit;
extern const char *const angle_units[ANGLE_UNITS];
double angle_in(AngleUnit u);           /* degrees in one of them */

void ties_pick(End e, bool more);       /* more: with the one chosen before; again, it goes */
bool ties_picked(EndKind kind, u32 id);
bool ties_pair(const Canvas *c, End *a, End *b);         /* the two that were chosen, if they are there */
bool ties_join(const Project *p, const Canvas *c, RelationKind kind, End a, End b);      /* it makes sense between those two */
bool ties_can(const Project *p, const Canvas *c, RelationKind kind);
void ties_add(const Project *p, const Canvas *c, RelationKind kind);     /* and its value is written on the canvas as soon as it is there */
/* A button for each kind, two in a row: the one that was clicked, or -1. */
int ties_buttons(Rect *c, int on);
void ties_remove(void);                 /* the chosen relation */
void ties_edit(void);                   /* writes its value on the canvas */

/* "Vertical 2", the name of a layer, and which part of it it is */
const char *ties_name(const Canvas *c, const End *e, char *out, size_t cap);
const char *ties_icon(const Canvas *c, const Relation *r);
/* The value with its unit, and back: another unit may be written, "2 in" or "0.5 rad". */
void ties_text(const Project *p, const Relation *r, char *out, size_t cap);
bool ties_read(const Project *p, const Relation *r, const char *s, double *value);
/* What somebody wrote for it: a number with its unit, or a formula such as d1 * 2. */
void ties_write(const Project *p, const Relation *r, const char *s);
/* What it is worth, or its formula when it has one: what is there to be written over. */
void ties_written(const Project *p, const Relation *r, char *out, size_t cap);
bool ties_blamed(u32 id);               /* it did not let the last thing be done, a moment ago */

/* True while the mouse is on one of them. */
bool ties_mouse(const Project *p, const Canvas *c, bool free);
void ties_draw(const Project *p, const Canvas *c, bool shown);

#endif
