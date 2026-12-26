/* A letter drawn by hand, for a text in which it does not look as the font says. It is made of
   closed curves through nodes, in sizes of the letter: where it stands is 0, 0, and y goes down.
   Nobody changes one that is in a text; another one takes its place. */
#ifndef IRO_DOC_FORM_H
#define IRO_DOC_FORM_H

#include "core/str.h"
#include "gfx/path.h"

enum { NODE_IN, NODE_AT, NODE_OUT };
/* What pulls from before, the node, and what pulls to the next, all of them in the plane of the letter. Its id
   is of nobody else in the project, as that of a layer: a formula may give any of these. */
typedef struct { double p[3][2]; u32 id; } FormNode;
typedef struct { int first, n; bool open; } FormLoop;      /* open: it does not come back to its first node */

typedef struct Form {
    volatile long refs;
    u32 id;                             /* not repeated in the project */
    u32 cp;                             /* the letter it is for */
    char name[48];                      /* of the letter itself, if nobody gave it another */
    double advance;                     /* how much it takes up, up to the next letter */
    bool plane;                         /* the drawing of a vector layer: in pixels, as far as it wants, and with curves that may be open */
    FormNode *node;
    FormLoop *loop;
    int nodes, loops;
} Form;

Form *form_new(const Form *like);       /* a copy to be changed, of nobody yet, with the same ids; NULL: an empty one */
void form_renew(Form *f);               /* it is another one: it and its nodes get their own ids */
Form *form_ref(Form *f);
void form_free(Form *f);                /* accepts NULL */
bool form_same(const Form *a, const Form *b);           /* the same drawing and the same room */

void form_outline(const Form *f, Path *out);            /* added to it */
bool form_box(const Form *f, double box[4]);            /* where it has ink; false: nowhere */
/* Those of a path that kept its pieces, with x = sx * x + dx and y = sy * y + dy. What is open is closed. */
void form_take(Form *f, const Path *p, double sx, double sy, double dx, double dy);

/* As the "d" of an SVG path. form_read takes that, or a whole SVG file with one or more; NULL when there is nothing. */
void form_write(const Form *f, StrBuf *out);
Form *form_read(const char *d);
Form *form_read_as(const char *d, bool plane);          /* plane: for a vector layer */

/* ---- changing one that is of nobody ---- */

int form_loop_of(const Form *f, int node);
int form_next(const Form *f, int node);                 /* around its loop */
int form_prev(const Form *f, int node);
bool form_smooth(const Form *f, int node);              /* does the curve go through without a corner? */
void form_set_smooth(Form *f, int node, bool on);
/* part: NODE_*. A smooth node stays so, unless `alone`. */
void form_drag(Form *f, int node, int part, double x, double y, bool alone);
/* One more node in the place t, from 0 to 1, after that one: the curve is the same. Its number. */
int form_split(Form *f, int node, double t);
void form_drop(Form *f, const u8 *gone);                /* those nodes; a loop with less than two goes too */
void form_add_circle(Form *f, double x, double y, double r);
/* The nearest place on it: the node before and how far after it. */
double form_closest(const Form *f, double x, double y, int *node, double *t);

#endif
