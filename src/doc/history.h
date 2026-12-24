/* Undo: the tiles as they were. Used only by the paint thread. */
#ifndef IRO_DOC_HISTORY_H
#define IRO_DOC_HISTORY_H

#include "doc/document.h"

typedef struct { int tile; u32 *px; } Saved;        /* NULL: it was paper */
typedef struct { VEC(Saved) v; } Step;

void history_clear(void);
void history_push(Step *s);                 /* takes the pixels; what could be redone is gone */
bool history_move(Doc *d, bool forward);    /* swaps the tiles of a step with those of the document */
int history_undo_count(void);
int history_redo_count(void);
u64 history_bytes(void);

#endif
