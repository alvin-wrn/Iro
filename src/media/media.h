/* The pixels of the layers that come from a picture or from text. */
#ifndef IRO_MEDIA_MEDIA_H
#define IRO_MEDIA_MEDIA_H

#include "doc/document.h"

/* Over a canvas of tw by th tiles; NULL when its file cannot be read. From any
   thread but the interface. */
Store *media_draw(const Project *p, const Origin *o, int tw, int th);

/* placed.c. The last picture is kept while it is being moved about. */
Store *placed_from(const u32 *px, int w, int h);        /* premultiplied, its corner at 0, 0 */
bool placed_load(const char *where, int *w, int *h, double *dpi, const char **why);
Store *placed_draw(const char *where, const Origin *o, int tw, int th);
void placed_forget(void);

/* letters.c */
Store *letters_draw(const Project *p, const Origin *o, int tw, int th);
Form *letters_form(const Project *p, const Origin *o, u32 cp);      /* that letter as its font has it, to be changed; NULL without the font */
Store *letters_part(const Project *p, const Origin *o, const int box[4]);      /* only the tiles that box touches */

/* The edges of all of it on the canvas, with its curves (in the pieces of the path) unless it is seen in perspective. False without its font. */
bool letters_outline(const Project *p, const Origin *o, const double m[9], Path *out);

/* shapes.c. only: nothing out of that box is wanted; or NULL. */
Store *shapes_draw(const Origin *o, int tw, int th, const int *only);

#endif
