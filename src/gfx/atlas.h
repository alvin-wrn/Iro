/* One picture of coverage with every letter and icon in use. */
#ifndef IRO_GFX_ATLAS_H
#define IRO_GFX_ATLAS_H

#include "core/base.h"

typedef struct { u64 key; i32 x, y, w, h, ox, oy; } AtlasItem;

/* The returned pointers hold until the next atlas_add. */
const AtlasItem *atlas_find(u64 key);
/* Makes room; *px is where to draw, with atlas_width() as stride. */
AtlasItem *atlas_add(u64 key, int w, int h, u8 **px);

const u8 *atlas_pixels(void);
int atlas_width(void);
int atlas_height(void);
/* Goes up when everything was thrown away and lists must be built again. */
u32 atlas_generation(void);
/* The rows written since the last call; false when there are none. */
bool atlas_take_dirty(int *y0, int *y1);
void atlas_mark_all_dirty(void);

#endif
