/* Shared by the files of the paint thread and nobody else. */
#ifndef IRO_DOC_PAINT_INTERNAL_H
#define IRO_DOC_PAINT_INTERNAL_H

#include "doc/history.h"
#include "doc/paint.h"

extern Project *work;                       /* the project of the paint thread, or NULL */
void work_notify(bool structure);           /* from any thread: there is something new */
void work_refuse(const char *why);
void work_changed(void);                    /* one more thing to save */
bool work_quiet(void);                      /* many changes are being made as one: nothing is shown nor remembered yet */
/* A step to go back to: takes them. ink: what the store had. */
void work_step(Project *before);
void work_step_blocks(u32 canvas, Store *s, SavedVec *v, struct InkLog *ink);

/* The pixels of that layer changed in that box: so do those that show it. */
void work_lives(const Canvas *c, const Layer *l, const int box[4]);

void work_refit(u32 canvas);            /* the same for what is tied to its references */

/* view.c: keeping what is on the screen up to date */
void view_mark(Canvas *c, Store *s, int tx, int ty);            /* a block changed */
void view_area(const Canvas *c, int layer, const int box[4]);             /* those tiles changed, because of that layer */
void view_mark_changes(const Project *old, const Project *now);
/* That box of a tile changed; made at once if it is being shown. */
void view_box(const Canvas *c, int layer, int tx, int ty, const int box[4]);
void view_refresh(bool thumbs);                                 /* makes what is wanted and old */
/* While something is dragged, tiles are made in a way that is quicker and a little less exact; settling makes those again. */
void view_hurry(bool on);
bool view_is_rough(void);
void view_settle(void);
bool work_waiting(void);            /* is there more to do already? */

/* stroke.c */
void stroke_begin(const Brush *b);
void stroke_to(float x, float y, float pressure);
void stroke_dab(float x, float y, float r, float alpha);
void stroke_flush(void);
void stroke_end(void);
/* For a copy in the middle of one: the layer tells what has been painted so far, until it is called again with what it gave. */
struct InkLog *stroke_swap(struct InkLog *k, bool back);
void filter_run(PaintFilter fn, void *user);

#endif
