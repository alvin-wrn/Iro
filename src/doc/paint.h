/* Changing the project. Calls return at once: a thread of its own takes them in
   order and spreads each one over the workers, tile by tile. */
#ifndef IRO_DOC_PAINT_H
#define IRO_DOC_PAINT_H

#include "doc/document.h"
#include "doc/tip.h"

/* Both are called on the interface thread. */
typedef struct {
    void (*changed)(bool structure);        /* false: only pixels */
    void (*refused)(const char *why);       /* a key of the texts: the layer is locked, or hidden */
} PaintEvents;

void paint_start(const PaintEvents *ev);
void paint_stop(void);
void paint_wait(void);                      /* until all that was asked is done */

/* For what goes ahead of the project while an edit is on its way: the ticket of the last thing asked,
   to be taken right after edit_do, and whether its result, or its refusal, is already in
   project_current(). When it was not, `changed` is called once it is. On the interface thread. */
u32 paint_ticket(void);
bool paint_landed(u32 ticket);

/* Becomes project_current() when its turn comes; NULL closes. Takes it. */
void paint_open(Project *p);
void paint_undo(void);
void paint_redo(void);
bool paint_can_undo(void);
bool paint_can_redo(void);
u32 paint_changes(void);                    /* since it was opened: what would have to be saved */
u64 paint_history_bytes(void);

/* ---- pixels of the active layer ---- */

typedef struct {
    u32 color;              /* 0xFFRRGGBB */
    float size;             /* diameter in pixels */
    float hardness;         /* 0 to 1, for one without a tip */
    float opacity;          /* the most a whole stroke can cover */
    float flow;             /* what each dab adds */
    float spacing;          /* between dabs, in diameters */
    bool erase;
    bool by_size, by_flow;  /* the pressure makes it smaller, or lighter */
    BrushTip tip;
} Brush;

void paint_begin(const Brush *b);
void paint_to(float x, float y);            /* a line of dabs from the last point */
void paint_pressed(float x, float y, float pressure);          /* the same, with a pen: from 0 to 1 */
void paint_dab(float x, float y, float size, float alpha);     /* a single one, anywhere */
void paint_end(void);

/* Runs fn over every tile, from several threads. (x, y) is the corner in the picture. */
typedef void (*PaintFilter)(u32 *px, int stride, int x, int y, int w, int h, void *user);
void paint_filter(PaintFilter fn, void *user);

/* ---- what is on the screen ---- */

/* The interface marks with `want` what it shows, and then calls this. */
void paint_show(void);
/* The part of the active layer with something in it, or of what is selected of it, in pixels; answers on the
   interface thread. An empty layer gives an empty box. */
void paint_bounds(void (*fn)(u32 layer, const int box[4]));

/* A copy of the project that will not change, given to a job of its own, which
   has to free it. */
void paint_freeze(void (*job)(Project *p, void *user), void *user);

#endif
