/* How the pixels of a layer join with what is under it. */
#ifndef IRO_DOC_BLEND_H
#define IRO_DOC_BLEND_H

#include "core/base.h"

typedef enum {
    BLEND_NORMAL,
    BLEND_DARKEN, BLEND_MULTIPLY, BLEND_COLOR_BURN, BLEND_LINEAR_BURN,
    BLEND_LIGHTEN, BLEND_SCREEN, BLEND_COLOR_DODGE, BLEND_ADD,
    BLEND_OVERLAY, BLEND_SOFT_LIGHT, BLEND_HARD_LIGHT,
    BLEND_DIFFERENCE, BLEND_EXCLUSION,
    BLEND_HUE, BLEND_SATURATION, BLEND_COLOR, BLEND_LUMINOSITY,
    BLEND_COUNT
} Blend;

extern const char *const blend_ids[BLEND_COUNT];        /* in files; also "blend.<id>" in the texts */
Blend blend_find(const char *id);
int blend_group(Blend b);               /* those of a kind go together in the menu */

/* Premultiplied BGRA; opacity from 0 to 255. */
void blend_row(u32 *under, const u32 *over, int n, Blend b, u32 opacity);
void blend_row_plain(u32 *under, const u32 *over, int n, Blend b, u32 opacity);        /* the same one by one: what the other has to give */

/* One colour over another, BGR from 0 to 1 and not premultiplied. */
void blend_one(Blend m, const float under[3], const float over[3], float out[3]);

#endif
