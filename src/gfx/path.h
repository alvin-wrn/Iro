/* Outlines made of straight pieces. Curves are cut into lines as they are added. */
#ifndef IRO_GFX_PATH_H
#define IRO_GFX_PATH_H

#include "core/base.h"

typedef struct { float x, y; } Pt;
typedef struct { int first, n; bool closed; } Sub;

/* What was asked for, before it was cut: 'M' and 'L' to p[2], 'C' with its two handles before, 'Z'. */
typedef struct { char kind; Pt p[3]; } PathPiece;

typedef struct {
    VEC(Pt) pt;
    VEC(Sub) sub;
    float tol;          /* how far a line may be from its curve, in path units */
    bool keep;          /* set by who wants the curves themselves too: */
    VEC(PathPiece) piece;
} Path;

void path_reset(Path *p, float tol);
void path_free(Path *p);
void path_move(Path *p, float x, float y);
void path_line(Path *p, float x, float y);
void path_quad(Path *p, float cx, float cy, float x, float y);
void path_cubic(Path *p, float ax, float ay, float bx, float by, float x, float y);
void path_arc(Path *p, float rx, float ry, float turn, bool large, bool sweep, float x, float y);
void path_close(Path *p);
Pt path_at(const Path *p);      /* the current point */

/* The "d" of an SVG path. False when it is broken; what came before is kept. */
bool path_svg(Path *p, const char *d);

#endif
