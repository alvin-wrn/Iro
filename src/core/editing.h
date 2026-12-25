/* Text of several lines while it is written: where the caret is, what is chosen,
   and what there was before each change. */
#ifndef IRO_CORE_EDITING_H
#define IRO_CORE_EDITING_H

#include "core/base.h"

typedef struct { char *s; int at; } EditingStep;
typedef struct {
    char *s;                            /* never NULL once begun */
    int n, at, mark;                    /* bytes; what is chosen goes from one to the other */
    VEC(EditingStep) steps;             /* `step` of them are before now */
    int step;
} Editing;

void editing_begin(Editing *e, const char *s);
void editing_end(Editing *e);
void editing_insert(Editing *e, const char *s);         /* in place of what is chosen; "" only takes that out */
int editing_back(const Editing *e, int at, bool word);
int editing_ahead(const Editing *e, int at, bool word);
void editing_word(Editing *e, int at);                  /* chooses it */
bool editing_undo(Editing *e);
bool editing_redo(Editing *e);
static inline int editing_from(const Editing *e) { return imin(e->at, e->mark); }
static inline int editing_to(const Editing *e) { return imax(e->at, e->mark); }

#endif
