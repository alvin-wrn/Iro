/* What a vector layer has drawn on it: curves with something that fills them and a line around. It is an
   Origin like that of a text, so it is moved, turned, bent and dressed as one, and never loses its curves. */
#ifndef IRO_DOC_SHAPE_H
#define IRO_DOC_SHAPE_H

#include "doc/origin.h"

/* `f` is only held by the origin: whoever made it lets go of it. The rest, as in `like`. m: from its plane to the canvas. */
Origin *shape_origin(const Origin *like, Form *f, const char *name);
/* In a plane where pixels are square. */
Form *shape_empty(void);
Form *shape_box(double x0, double y0, double x1, double y1);
Form *shape_ellipse(double x0, double y0, double x1, double y1);
/* inner: how far the points between tips are, from 0 to 1 of the radius; 1: a polygon. The first tip is at `angle`, in degrees, 0 is up. */
Form *shape_star(double x, double y, double r, int tips, double inner, double angle);
Form *shape_line(double x0, double y0, double x1, double y1);

/* The same one in another plane, with ids of its own. */
Form *shape_through(const Form *f, const double m[9]);
bool shape_holds(const Form *f, double x, double y);            /* is it inside of it? */

/* With its corners as they are seen: another one, or the same held once more. */
Form *shape_rounded(const Form *f, double radius);
/* The two parts of what is seen, as closed outlines in its own plane; tol, in its pixels too. */
void shape_filled(const Origin *o, float tol, Path *out);
void shape_lined(const Origin *o, float tol, Path *out);
extern const char *const cap_ids[CAPS], *const join_ids[JOINS];         /* as SVG calls them */

#endif
