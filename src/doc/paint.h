/* Changing the project. Calls return at once: a thread of its own takes them in
   order and spreads each one over the workers, tile by tile. */
#ifndef IRO_DOC_PAINT_H
#define IRO_DOC_PAINT_H

#include "doc/document.h"
#include "doc/nib.h"
#include "doc/sway.h"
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
    Nib *nib;               /* its shape, in place of the tip and the hardness; or NULL */
    const Sway *sway;       /* how that changes as it goes, SWAYS of them; or NULL */
    double way;             /* how much of that way was gone before the first touch, in pixels */
} Brush;                    /* who gives one keeps what it points to */

void paint_begin(const Brush *b);
void paint_to(float x, float y);            /* a line of dabs from the last point */
void paint_pressed(float x, float y, float pressure);          /* the same, with a pen: from 0 to 1 */
void paint_dab(float x, float y, float size, float alpha);     /* a single one, anywhere */
void paint_end(void);

/* Runs fn over every tile, from several threads. (x, y) is the corner in the picture. */
typedef void (*PaintFilter)(u32 *px, int stride, int x, int y, int w, int h, void *user);
void paint_filter(PaintFilter fn, void *user);

/* ---- many changes as one ---- */

/* fn runs on the paint thread, and changes the project with the functions below. When it ends
   all of it is one step, or nothing at all if it returns false. */
typedef bool (*PaintJob)(void *user);
void paint_run(PaintJob fn, void (*then)(void *user), void *user);          /* then: on the interface thread, once it is seen; or NULL */
/* The same with a project that is of nobody else, and from any thread, when the paint thread is
   not running. Takes it, and gives it back changed; NULL if fn returned false. */
Project *paint_run_alone(Project *p, PaintJob fn, void *user);
/* After each change, before it is seen: to keep formulas right. It returns true if it did something. */
extern bool (*paint_after)(void);

struct Edit;
const Project *run_project(void);               /* as it is now; another one after each change. NULL when there is none */
/* false when it is refused, and why. whole: as if nothing were selected. */
bool run_edit(const struct Edit *e, bool whole, const char **refused);          /* what it holds is still of who calls */
bool run_stroke(u32 layer, const Brush *b, const float (*pt)[3], int n, const char **refused);    /* x, y, pressure */
bool run_filter(u32 layer, PaintFilter fn, void *user, const char **refused);
void run_rules(Rules *r);                       /* takes it */
void run_dress(void);                           /* effects are made now: for looking at pixels */

/* ---- what is on the screen ---- */

/* The interface marks with `want` what it shows, and then calls this. */
void paint_show(void);
/* The part of the active layer with something in it, or of what is selected of it, in pixels; answers on the
   interface thread. An empty layer gives an empty box. */
void paint_bounds(void (*fn)(u32 layer, const int box[4]));

/* Where the references of that layer are has to be looked for again (refs.h). */
void paint_refs(u32 layer);

/* A copy of the project that will not change, given to a job of its own, which
   has to free it. */
void paint_freeze(void (*job)(Project *p, void *user), void *user);

#endif
