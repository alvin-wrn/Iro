/* A part of the pixels of a layer, taken apart and put back. */
#ifndef IRO_DOC_PART_H
#define IRO_DOC_PART_H

#include "doc/document.h"

/* As much of each pixel as c says; with `rest`, what c leaves. */
Store *part_take(const Store *s, const Cover *c, bool rest);
/* One over the other, over a canvas of tw by th tiles. */
Store *part_join(const Store *under, const Store *over, int tw, int th);

#endif
