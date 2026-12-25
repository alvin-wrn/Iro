/* What helps to place things: rulers, guides and the magnet. */
#ifndef IRO_CANVAS_ASSIST_H
#define IRO_CANVAS_ASSIST_H

#include "core/json.h"

/* The lines for composing (grid.c). */
typedef enum { OVER_THIRDS, OVER_GOLDEN, OVER_SPIRAL, OVER_DIAGONALS, OVER_TRIANGLES, OVER_CENTER, OVER_SAFE, OVERLAYS } Overlay;
extern const char *const overlay_ids[OVERLAYS];

typedef struct {
    bool rulers;
    bool guides, locked;                /* seen; cannot be moved with the mouse */
    bool snap;                          /* the magnet, and to what: */
    bool to_guides, to_edges, to_middle;
    bool strokes;                       /* and what is painted goes along the guides (follow.h) */
    bool grid, to_grid;
    bool overlay[OVERLAYS];
    int overlay_turn;                   /* 0 to 3: turned over sideways, upside down */
    double grid_step, grid_parts;       /* pixels of the picture; in how many parts each */
    double grid_strength;               /* 0 to 100 */
    u32 grid_color;
    bool ties;                          /* the dimensions between guides are seen */
    bool pixels;                        /* what is not made of pixels is seen with those it will have, too */
    bool percent;                       /* lengths are shown as a part of the canvas */
    int angle_unit;                     /* AngleUnit */
    bool aspect;                        /* pixels that are not square are seen as they are */
    double range;                       /* how far it reaches, in dp of the screen */
    double force;                       /* 0 to 100: see snap_pull */
} Assist;

extern Assist assist;

void assist_save(JsonOut *w, const char *key);
void assist_load(const Json *j);

#endif
