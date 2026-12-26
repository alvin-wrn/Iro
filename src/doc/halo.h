/* A halo is a shadow, a glow and an outline, which are the same with other colours: what is
   seen around a layer, drawn in a plane whose middle is its edge. */
#ifndef IRO_DOC_HALO_H
#define IRO_DOC_HALO_H

#include "doc/effects.h"

/* Those that come with Iro. The texts are "halo.<id>". */
#define HALO_PRESETS 12
#define HALO_TIP .2                     /* how round what is around each point is, in the plane */
extern const char *const halo_preset_ids[HALO_PRESETS];
Fx halo_preset(int i);
/* How it looks, and not where it falls nor what it is of, taken from another. */
void halo_dress(Fx *f, const Fx *like);

/* Those that mix take the colour that would be there without them: that of the others that reach that place, as much of each
   as it is near and as opaque as it is beside the rest. When nothing there is seen at all, only as near as it is. */
void halo_mix(Fx *f);
void halo_keep(const Fx *f, HaloPoint *p);      /* to where a point can be, with that symmetry */
/* What is seen stays as close as it can: points that were repeated appear, or go. */
void halo_set_even(Fx *f, Even e);
int halo_add(Fx *f, HaloPoint p);               /* where it is now, or -1 when no more fit */
void halo_remove(Fx *f, int i);
/* The places where a point is seen, itself the first; returns how many. A ring is only one. */
int halo_copies(const Fx *f, int i, float at[4][2]);
void halo_length(Fx *f, int side, float px);    /* with its symmetry: the others that go with it too */
/* How far it goes towards (c, s), of length 1. */
static inline float halo_reach(const float v[FX_VALUES], float c, float s)
{
    return c * c * v[c >= 0 ? HALO_RIGHT : HALO_LEFT] + s * s * v[s >= 0 ? HALO_UP : HALO_DOWN];
}

#endif
