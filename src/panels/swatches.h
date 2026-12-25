/* What the colour panel shows under the wheel when it is asked for: the colours that go with the one
   in use, and the palettes of the project. Each colour of a palette is a variable of the project,
   with the name of the palette and a number: whatever follows it changes with it. */
#ifndef IRO_PANELS_SWATCHES_H
#define IRO_PANELS_SWATCHES_H

#include "color/harmony.h"
#include "doc/document.h"
#include "ui/ui.h"

typedef struct { bool on; int harmony; } Swatches;
extern Swatches swatches;               /* kept in the configuration */

void swatches_keep(const Project *p, const char *palette, const u32 *rgb, int n);        /* as colours of the project */
void swatches_draw(Rect *c);            /* takes what it uses from the top */
/* The colour they are made from: that in use, but for when it was taken from them. hue: from 0 to 1. */
u32 swatches_base(float *hue);

/* The name of a colour of a palette without its number, and the number; 0: it has none. */
int palette_part(const char *name, char *palette, size_t cap);

#endif
