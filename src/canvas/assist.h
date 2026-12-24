/* What helps to place things: rulers, guides and the magnet. */
#ifndef IRO_CANVAS_ASSIST_H
#define IRO_CANVAS_ASSIST_H

#include "core/json.h"

typedef struct {
    bool rulers;
    bool guides, locked;                /* seen; cannot be moved with the mouse */
    bool snap;                          /* the magnet, and to what: */
    bool to_guides, to_edges, to_middle;
    bool strokes;                       /* it also pulls the brush */
    double range;                       /* how far it reaches, in dp of the screen */
    double force;                       /* 0 to 100: see snap_pull */
} Assist;

extern Assist assist;

void assist_save(JsonOut *w, const char *key);
void assist_load(const Json *j);

#endif
