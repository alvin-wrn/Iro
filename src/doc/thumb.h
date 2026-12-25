/* A miniature: the paint thread fills it when somebody wants it. */
#ifndef IRO_DOC_THUMB_H
#define IRO_DOC_THUMB_H

#include "core/base.h"
#include "platform/win.h"

#define THUMB 48                                    /* the longest side */

typedef struct { SRWLOCK lock; volatile LONG rev, made, want; u32 px[THUMB * THUMB]; } Thumb;
void thumb_init(Thumb *t);
void thumb_size(int w, int h, int *tw, int *th);

#endif
