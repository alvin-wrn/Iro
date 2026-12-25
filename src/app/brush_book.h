/* The brushes the user keeps, in brushes.json, and those in use the last time. */
#ifndef IRO_APP_BRUSH_BOOK_H
#define IRO_APP_BRUSH_BOOK_H

#include "doc/nib.h"
#include "doc/sway.h"

#define BRUSH_MOST 5e5                  /* only so that numbers go on being exact: nobody gets there */

typedef struct {
    char name[64];
    double size;                        /* from the centre of the shape to the farthest of it, in pixels */
    double opacity, flow, spacing;      /* % */
    bool by_size, by_flow;              /* what the pressure of a pen changes */
    Nib *nib;
    Sway sway[SWAYS];
} BrushSet;

BrushSet brush_usual(bool erase);
void brush_set(BrushSet *to, const BrushSet *from);     /* what `to` had is let go */
void brush_leave(BrushSet *b);
const Sway *brush_sway(const BrushSet *b);              /* NULL when nothing changes as it goes */

int book_count(void);
const BrushSet *book_at(int i);
void book_keep(const char *name, const BrushSet *b);    /* in the place of the one with that name, if there is */
void book_forget(int i);
/* From any thread. False if there is none; if not, `out` is for brush_leave. */
bool book_find(const char *name, BrushSet *out);

bool book_last(BrushSet now[2]);                        /* the brush and the eraser, as they were left */
void book_leave(const BrushSet now[2]);

#endif
