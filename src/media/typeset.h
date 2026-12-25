/* Where each letter goes. In the pixels of the text itself: the first line stands
   at y = 0, and y goes down. */
#ifndef IRO_MEDIA_TYPESET_H
#define IRO_MEDIA_TYPESET_H

#include "doc/origin.h"
#include "gfx/font.h"

typedef struct { int glyph, at; double x, y; const Form *form; } Letter;       /* at: its byte in the text; form: of the origin, or NULL */
typedef struct { int from, to; double x, y, width; } Line;      /* from, to: bytes of the text; without the \n */
typedef struct {
    VEC(Letter) letter;                 /* only those with something to draw, or that may have it */
    VEC(Line) line;                     /* one at least */
    double *caret;                      /* x before each byte, and after the last */
    int n;                              /* bytes */
    double up, down;                    /* how high and how deep lines are, both positive */
    double box[4];                      /* around all the lines */
} Typeset;

void typeset(const Font *f, const Origin *o, Typeset *out);
void typeset_free(Typeset *t);
int typeset_line(const Typeset *t, int at);             /* which line is that byte in */
int typeset_at(const Typeset *t, double x, double y);   /* the closest place between letters */

#endif
