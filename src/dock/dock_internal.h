/* Shared by the files of dock/ and nobody else. */
#ifndef IRO_DOCK_INTERNAL_H
#define IRO_DOCK_INTERNAL_H

#include "dock/dock.h"

typedef enum {
    OP_OPEN, OP_CLOSE, OP_FLOAT, OP_ACTIVATE, OP_DEFAULT, OP_FORGET, OP_RAISE, OP_DROP, OP_DROP_FLOAT
} DockOpKind;

typedef struct {
    DockOpKind kind;
    char panel[64];
    bool whole;                 /* with all the tabs of its group */
    u32 target;                 /* node; 0 = the whole workspace */
    Side side;
    int index;                  /* among the tabs, for SIDE_CENTER; -1 = last */
    float x, y;                 /* dp, for floating */
} DockOp;

extern Tree dock_tree;
void dock_queue(DockOp op);
void dock_apply(void);
void dock_tell_visible(void);
void dock_work(void);                   /* no longer at rest */
Node *dock_node(u32 id);

#define TAB_H 26.f

/* Dragging a tab (drag.c). */
void drag_begin(const char *panel, Rect tab, bool whole);      /* whole: its group, with every tab */
bool drag_active(void);
const char *drag_panel(void);
void drag_update(Rect area);            /* from the view that holds the mouse */
Rect dock_area(void);
/* The place among the tabs of a group for an x. */
int dock_tab_slot(const Node *n, float x);

#endif
