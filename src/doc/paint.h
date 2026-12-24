/* Changing the picture. Calls return at once: a thread of its own takes them in
   order and spreads each one over the workers, tile by tile. */
#ifndef IRO_DOC_PAINT_H
#define IRO_DOC_PAINT_H

#include "doc/document.h"

typedef struct {
    u32 color;              /* 0xFFRRGGBB */
    float size;             /* diameter in pixels */
    float hardness;         /* 0 to 1 */
    float opacity;          /* the most a whole stroke can cover */
    float flow;             /* what each dab adds */
    float spacing;          /* between dabs, in diameters */
    bool erase;
} Brush;

/* changed() is called on the interface thread when there is something new to show. */
void paint_start(void (*changed)(void));
void paint_stop(void);

void paint_open(Doc *d);                    /* becomes doc_current() when its turn comes; NULL closes */
void paint_begin(const Brush *b);
void paint_to(float x, float y);            /* a line of dabs from the last point */
void paint_dab(float x, float y, float size, float alpha);     /* a single one, anywhere */
void paint_end(void);
void paint_undo(void);
void paint_redo(void);
bool paint_can_undo(void);
bool paint_can_redo(void);

/* Runs fn over every tile, from several threads. (x, y) is the corner in the picture. */
typedef void (*PaintFilter)(u32 *px, int stride, int x, int y, int w, int h, void *user);
void paint_filter(PaintFilter fn, void *user);

void paint_wait(void);                      /* until all that was asked is done */
u64 paint_history_bytes(void);

#endif
