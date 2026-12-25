/* The composition measured while it is made: it is studied again after each change, apart, and
   what comes out goes over the canvas. It only works while somebody looks at it. */
#ifndef IRO_CANVAS_INSIGHT_H
#define IRO_CANVAS_INSIGHT_H

#include "analysis/study.h"
#include "canvas/view.h"

typedef enum { INSIGHT_WEIGHT, INSIGHT_LINES, INSIGHT_COLORS, INSIGHTS } InsightKind;
extern const char *const insight_ids[INSIGHTS];

typedef struct {
    int kind;                   /* InsightKind */
    bool over;                  /* it is seen on the canvas */
    bool watched;               /* the panel is in view */
    u32 tone;                   /* the colour that is looked for on the canvas, or 0 */
} Insight;
extern Insight insight;

/* The last one of that canvas, that may be of a moment ago; NULL while there is none. It asks for another when it is old. */
const Study *insight_study(const Canvas *c);
void insight_draw(const Canvas *c);
void insight_toggle(InsightKind k);     /* on the canvas */

extern const u32 insight_way[FLOWS];     /* the colour of each kind of line */

#endif
