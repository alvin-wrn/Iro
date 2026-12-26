/* What is painted on a text, letter by letter: taking it from a stroke, and putting it
   again wherever its letter is now. */
#ifndef IRO_MEDIA_RETOUCH_H
#define IRO_MEDIA_RETOUCH_H

#include "doc/document.h"
#include "media/fonts.h"
#include "media/typeset.h"

/* A tile of a stroke: how covered each pixel is, of 65535. was: what there was before it,
   when it has to stay inside of that; or NULL. */
typedef struct { int tx, ty; const u16 *cover; const u32 *was; } Inked;
typedef struct { const Inked *v; int n; u32 color; float opacity; bool erase; } Ink;

/* From the paint thread. */
bool retouch_can(const Project *p, const Origin *o);                    /* its font is here, and it has letters */
Origin *retouch_take(const Project *p, const Origin *o, const Ink *ink);        /* NULL when it touched nothing */

/* For letters.c. */
typedef struct { const Retouch *r; double back[9]; int box[4], dx, dy, fine; bool exact; } Placed;
const Letter *retouch_letter(const Typeset *t, int at);
bool retouch_place(const Retouch *r, const Letter *l, const Font *const *f, const Origin *o, Placed *out);
void retouch_draw(const Placed *p, int n, Store *s, int tile);          /* over what that block has */

/* letters.c */
/* Its font, and then those for what it does not have, or NULL for one that is nowhere. */
typedef struct { Typeface **face; const Font **v; int n; } Faces;
bool letters_faces(const Project *p, const Origin *o, Faces *out);      /* false, and nothing held, without the first */
void letters_leave(Faces *f);

#endif
