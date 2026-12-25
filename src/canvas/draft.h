/* A guide that is being drawn, click by click, in one of several ways. */
#ifndef IRO_CANVAS_DRAFT_H
#define IRO_CANVAS_DRAFT_H

#include "canvas/view.h"

typedef enum {
    DRAFT_LINE,                                         /* two places */
    DRAFT_CIRCLE, DRAFT_CIRCLE_2, DRAFT_CIRCLE_3,       /* middle and radius; from side to side; three of its places */
    DRAFT_ARC_3, DRAFT_ARC_CENTER,                      /* where it begins and ends, and one more; its middle and both ends */
    DRAFT_THROUGH, DRAFT_SMOOTH, DRAFT_BEZIER,          /* as many as wanted */
    DRAFT_WAYS
} DraftWay;

void draft_down(DraftWay way);          /* at the pointer */
void draft_move(void);
void draft_up(void);
void draft_draw(bool here);             /* and the keys: Enter, Escape, Backspace */
bool draft_on(void);
void draft_end(bool keep);              /* keep: with the places it has, if they are enough */
int draft_count(void);                  /* how many places it has */

#endif
