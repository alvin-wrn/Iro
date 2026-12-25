/* The lines of a composition: the edges that go straight for a while, which way they go, and
   whether they aim at one place. A curve is several of them. Angles are of the screen, clockwise
   from the horizontal, from 0 to 180. */
#ifndef IRO_ANALYSIS_LINES_H
#define IRO_ANALYSIS_LINES_H

#include "analysis/look.h"

typedef enum { FLOW_CALM, FLOW_FIRM, FLOW_DYNAMIC, FLOWS } Flow;     /* lying, standing, and the others */

typedef struct {
    float x0, y0, x1, y1;       /* from 0 to 1 of the canvas */
    float angle, strength;      /* its length by how much it is seen */
    Flow way;
    bool aims;                  /* at the point */
} Stroke;

typedef struct { double angle, part; } Direction;      /* the part of all the strength that goes that way, more or less 10 degrees */

#define ROSE 36

typedef struct {
    VEC(Stroke) v;              /* the strongest first */
    double way[FLOWS];           /* the part of each */
    float rose[ROSE];           /* 5 degrees each; the longest is 1 */
    Direction main[3];
    int mains;
    double order;               /* 0: they go every way; 1: all go the same one */
    bool meet;                  /* many aim at a place, that may be out of the canvas: */
    double x, y, part;          /* from 0 to 1, and the part of them that do */
} Lines;

void lines_make(Lines *o, const Look *l);
void lines_free(Lines *o);

#endif
