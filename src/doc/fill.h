/* A colour, or several that go into each other, over what a layer has and only where it has it.
   Where each one falls is said of the layer or of the whole canvas. */
#ifndef IRO_DOC_FILL_H
#define IRO_DOC_FILL_H

#include "doc/effects.h"

typedef enum { FILL_SOLID, FILL_LINEAR, FILL_RADIAL, FILL_CONIC, FILL_SHAPES } FillShape;
typedef enum { FILL_CONTENT, FILL_CANVAS, FILL_FRAMES } FillFrame;
extern const char *const fill_shape_ids[FILL_SHAPES], *const fill_frame_ids[FILL_FRAMES];       /* in files; also "fill.<id>" in the texts */

void fill_tidy(Fx *f);                  /* its stops in order, and one at least */
int fill_add(Fx *f, HaloPoint p);       /* its place, or -1 */
/* At t of the way from the first end to the last, BGRA and not premultiplied. */
void fill_at(const Fx *f, float t, float out[4]);

/* From a place to that of the gradient (u = m[0] x + m[1] y + m[2], v = m[3] x + m[4] y + m[5]), in that box: a linear one goes
   with u, a radial one with how far it is from 0, 0, and a conic one with the angle, clockwise. */
void fill_place(const Fx *f, const double box[4], double m[6]);
static inline float fill_way(FillShape s, float u, float v)
{
    if (s == FILL_SOLID) return 0;
    if (s == FILL_LINEAR) return u;
    if (s == FILL_RADIAL) return sqrtf(u * u + v * v);
    float t = atan2f(v, u) / (2 * IRO_PI);
    return t < 0 ? t + 1 : t;
}

#endif
