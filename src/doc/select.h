/* Ways of selecting a part of a canvas. */
#ifndef IRO_DOC_SELECT_H
#define IRO_DOC_SELECT_H

#include "doc/document.h"
#include "gfx/path.h"

typedef enum {
    SELECT_ALL, SELECT_NONE, SELECT_INVERT,
    SELECT_RECT, SELECT_ELLIPSE,        /* box */
    SELECT_LASSO,                       /* pt */
    SELECT_WAND,                        /* box: x, y; by: how far a colour may be, of 255; touching, all */
    SELECT_LAYER,                       /* what the active layer has */
    SELECT_GROW, SELECT_FEATHER,        /* by: pixels; to grow, less than 0 makes it smaller */
    SELECT_SHIFT                        /* box: dx, dy */
} SelectKind;
typedef enum { WAY_NEW, WAY_ADD, WAY_TAKE, WAY_CROSS, WAYS } SelectWay;         /* with what was selected */
typedef struct {
    SelectKind kind;
    SelectWay way;
    double box[4], by, feather;         /* feather: of what is being selected, before it joins the rest */
    bool touching, all;                 /* touching: only what can be reached from there; all: every layer counts */
    VEC(Pt) pt;
} Selection;

/* NULL: nothing is selected, which is the same as everything. */
Cover *select_make(const Canvas *c, const Cover *old, const Selection *s);

#endif
