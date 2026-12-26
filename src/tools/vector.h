/* What the tools that draw with curves share: how what they draw looks, and seeing it on the canvas. */
#ifndef IRO_TOOLS_VECTOR_H
#define IRO_TOOLS_VECTOR_H

#include "doc/document.h"
#include "ui/ui.h"

const Layer *vector_layer(void);                /* the active one when it is a drawing, or NULL */
Origin vector_next(bool open);                  /* how the next one will be; open: it is only a line */
/* A new layer with it, or the one with that id as it is now. It lets go of the form. Its id. */
u32 vector_put(u32 layer, const Origin *like, Form *f, const char *name, u32 gesture);
void vector_plane(double m[9]);                 /* from a plane of square pixels to the canvas */
bool vector_back(const double m[9], double x, double y, double *u, double *v);
void vector_draw(const Form *f, double round, const double m[9], u32 color);           /* its curves, over the picture */
void vector_knob(double x, double y, float size, bool round, u32 color);                /* a place of the canvas */
/* The fill and the line of the active one, and of those that come after. */
void vector_options(Rect *r, bool open);
/* With the keyboard, the keys that a tool did not want are for the program. */
void vector_pass_keys(void);

#endif
