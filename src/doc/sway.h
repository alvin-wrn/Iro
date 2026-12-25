/* How the shape of a brush changes as it goes: a curve for each thing, over the way
   gone since the first touch of the stroke. At the end of its cycle it begins again. */
#ifndef IRO_DOC_SWAY_H
#define IRO_DOC_SWAY_H

#include "core/base.h"

typedef enum { SWAY_ANGLE, SWAY_SKEW_X, SWAY_SKEW_Y, SWAY_SCALE, SWAY_WIDTH, SWAY_HEIGHT, SWAY_FADE, SWAYS } SwayKind;
extern const char *const sway_ids[SWAYS];       /* also "sway.<id>" in the texts */
extern const char *const sway_units[SWAYS];     /* degrees, or % more or less than what it is */

#define SWAY_POINTS 64

/* x: from 0 to 1 of the cycle, the first and the last at its ends; y: in its unit, and 0
   changes nothing. The curve goes through all of them and never past two that are together. */
typedef struct {
    int n;
    float cycle;                        /* in pixels */
    float range;                        /* how much of y the graph shows, up and down */
    float at[SWAY_POINTS][2];
} Sway;

Sway sway_usual(int kind);
bool sway_idle(const Sway *s);          /* it changes nothing */
float sway_at(const Sway *s, double way);
int sway_add(Sway *s, float x, float y);                /* its place, or -1 */
void sway_remove(Sway *s, int i);
void sway_move(Sway *s, int i, float x, float y);

/* Of the seven of a brush: what they make of a shape of that radius after that way, as the
   matrix m (x' = m[0] x + m[1] y), and of how much it paints. */
void sway_form(const Sway *all, double way, float r, float m[4], float *paints);
float sway_most(const Sway *all);       /* how much larger than itself it may be */

#endif
