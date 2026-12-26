/* Where each letter goes. Lines are always made on a flat plane, one under another and with y
   going down. From there they go to the plane of the text: as they are, turned into columns, or
   along a curve. Whoever writes on it works on the flat one, so it is written on where it is seen.

     typeset.c  letters, lines, and boxes
     fill.c     outlines, and lines as big as there is room
     rail.c     curves */
#ifndef IRO_MEDIA_TYPESET_H
#define IRO_MEDIA_TYPESET_H

#include "doc/origin.h"
#include "gfx/font.h"

/* at: its byte in the text; font: which one; form: of the origin, or NULL. A place of the letter, in sizes and
   with y down, goes to x + k * (c * X - s * Y), y + k * (s * X + c * Y). flat: where it begins in its line. */
typedef struct { int glyph, at, font, line; double x, y, k, c, s, flat; const Form *form; } Letter;
typedef struct { int from, to; double x, y, width, k, up, down; } Line;      /* on the flat plane. from, to: bytes of the text; without the \n. k: how much bigger */
typedef struct Rail Rail;
typedef struct {
    VEC(Letter) letter;                 /* only those with something to draw, or that may have it */
    VEC(Line) line;                     /* one at least */
    double *caret;                      /* x before each byte, and after the last, on the flat plane */
    int n;                              /* bytes */
    double up, down;                    /* how high and how deep lines are, both positive, before being made bigger */
    double box[4];                      /* around all the lines, on the flat plane */
    bool columns;
    Rail *rail;
} Typeset;

/* The first font is that of the text, and has to be there; of the others some may be NULL. */
void typeset(const Font *const *f, int fonts, const Origin *o, Typeset *out);
void typeset_free(Typeset *t);
int typeset_line(const Typeset *t, int at);             /* which line is that byte in */
int typeset_at(const Typeset *t, double x, double y);   /* the closest place between letters, on the flat plane */
void typeset_to(const Typeset *t, double x, double y, double *px, double *py);          /* from the flat plane to that of the text */
void typeset_from(const Typeset *t, double px, double py, double *x, double *y);
static inline void letter_place(const Letter *l, double x, double y, double *px, double *py)
{
    *px = l->x + l->k * (l->c * x - l->s * y);
    *py = l->y + l->k * (l->s * x + l->c * y);
}

/* ---- among its files ---- */

/* ink: from where it begins and stands, already lying or standing. */
typedef struct { int at, next, font, glyph; const Form *form; double start, wide, half, ink[4]; bool blank, hard, stands, may; } Item;      /* half: of what it takes up when it does not stand, in sizes. hard: the \n; may: a line may begin here */
typedef struct { int a, b; } Cut;       /* the letters of a line */
typedef struct {
    Typeset *t;
    const Origin *o;
    Item *v;
    int n;
    double size, extra, step;
    double measure, depth, left, top;   /* of its box, on the flat plane; 0: it has no end */
} Setting;

/* The end of the line that begins there, that has no more room than that. */
int setting_cut(const Setting *s, int a, double room, bool *broken);
/* A line where it is told; x is where its first letter begins. */
void setting_put(Setting *s, Cut c, double x, double y, double k);
static inline double setting_x(const Setting *s, int a, int i) { return s->v[i].start - s->v[a].start; }
bool setting_fill(Setting *s);          /* false: there is nothing to fill, and it has no outline */

Rail *rail_new(const Form *f);          /* NULL when it goes nowhere */
void rail_free(Rail *r);
double rail_length(const Rail *r);
/* The place that far along, and which way it goes. */
void rail_at(const Rail *r, double along, double p[2], double way[2]);
void rail_near(const Rail *r, double x, double y, double *along, double *away);          /* away: down is more */

#endif
