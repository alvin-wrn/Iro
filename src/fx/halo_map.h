/* The plane of a halo worked out from its points: what colour there is in each place. */
#ifndef IRO_FX_HALO_MAP_H
#define IRO_FX_HALO_MAP_H

#include "doc/halo.h"

#define HALO_TURNS 128                  /* a multiple of 4 */
#define HALO_STEPS 128
#define HALO_FINE 1024

/* Premultiplied BGRA, from 0 to 1. By how far, and by where: a number that goes once around
   from 0 to HALO_TURNS, counterclockwise from the right. */
typedef struct {
    bool ring;                          /* the same all around: only `mean` is worked out */
    float mean[HALO_FINE + 2][4], at[HALO_TURNS + 1][HALO_STEPS + 2][4];
} HaloMap;

void halo_map(HaloMap *m, const Fx *f);
/* Towards (x, y), of any length but 0. `sure`: 0, the mean of all around; 1, exactly there. */
void halo_look(const HaloMap *m, float x, float y, float far_, float sure, float out[4]);

#endif
