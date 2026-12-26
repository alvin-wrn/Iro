/* Undo. Used only by the paint thread. A step is either the blocks of a layer as
   they were, or the whole project as it was, which shares nearly everything with
   the one there is now. */
#ifndef IRO_DOC_HISTORY_H
#define IRO_DOC_HISTORY_H

#include "doc/document.h"

typedef struct { int tx, ty; Block *block; } Saved;     /* NULL: there was nothing */
typedef VEC(Saved) SavedVec;

void history_clear(void);
/* Both take what they are given; what could be redone is gone. ink: what the store had. */
void history_push_blocks(u32 canvas, Store *store, SavedVec *v, struct InkLog *ink);
void history_push_project(Project *before, const Project *now, u32 gesture);
/* The project before the last step, if that one belongs to the same gesture: one
   drag of a slider is one step. */
const Project *history_base(u32 gesture);

/* Swaps a step with what there is now. For blocks, tells which through moved(). */
typedef void (*HistoryMoved)(u32 canvas, Store *store, int tx, int ty);
bool history_move(Project **now, bool forward, HistoryMoved moved);
int history_undo_count(void);
int history_redo_count(void);
u64 history_bytes(void);

#endif
