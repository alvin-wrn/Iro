/* Text of several lines while it is written: where the carets are, what is chosen,
   and what there was before each change. */
#ifndef IRO_CORE_EDITING_H
#define IRO_CORE_EDITING_H

#include "core/base.h"

typedef struct {
    int at, mark;                       /* bytes; what is chosen goes from one to the other */
    double goal;                        /* the column that up and down follow, or below 0 */
} Caret;
typedef VEC(Caret) Carets;
typedef struct { char *s; int *who; Carets c; int main; } EditingStep;
typedef struct {
    char *s;                            /* never NULL once begun */
    int n;
    int *who;                           /* where each byte was in the text it began with, or -1: it was written after */
    Carets c;                           /* one at least, in order and apart from each other */
    int main;                           /* the last one that was put */
    bool whole;                         /* what is looked for are whole words */
    VEC(EditingStep) steps;             /* `step` of them are before now */
    int step;
} Editing;

void editing_begin(Editing *e, const char *s);
void editing_end(Editing *e);
/* In place of what is chosen, at every caret; "" only takes that out. With as many
   lines as carets, one for each. */
void editing_insert(Editing *e, const char *s);
int editing_back(const Editing *e, int at, bool word);
int editing_ahead(const Editing *e, int at, bool word);
/* What is around a place: from a to b. */
typedef enum { SPAN_PLACE = 1, SPAN_WORD, SPAN_LINE } Span;
void editing_span(const Editing *e, int at, Span by, int *a, int *b);
void editing_word(Editing *e);                          /* the main one chooses the word it is in */
void editing_put(Editing *e, int at, int mark);         /* only one */
void editing_also(Editing *e, int at);                  /* one more, or one less if it was there */
void editing_alone(Editing *e);                         /* only the main one */
bool editing_next(Editing *e);                          /* what is chosen, also where it comes next; first of all, the word */
void editing_tidy(Editing *e);                          /* after moving them: those that meet become one */
bool editing_some(const Editing *e);                    /* is anything chosen? */
char *editing_chosen(const Editing *e);                 /* mem_free; one line for each */
bool editing_undo(Editing *e);
bool editing_redo(Editing *e);
static inline int caret_from(Caret c) { return imin(c.at, c.mark); }
static inline int caret_to(Caret c) { return imax(c.at, c.mark); }
static inline Caret *editing_main(const Editing *e) { return &e->c.v[e->main]; }

#endif
