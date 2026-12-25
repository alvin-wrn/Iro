/* The plane where the silhouette of a brush is drawn: its pieces, their nodes, and what draws new
   ones. It has no edges: it goes on past what is seen, and the wheel comes nearer or goes away. */
#ifndef IRO_TOOLS_NIB_PLANE_H
#define IRO_TOOLS_NIB_PLANE_H

#include "doc/nib.h"
#include "ui/ui.h"

typedef enum { PLANE_NODES, PLANE_FREE, PLANE_LINES, PLANE_BOX, PLANE_OVAL, PLANE_TOOLS } PlaneTool;

typedef struct {
    PlaneTool tool;
    bool takes;                         /* what is drawn is taken out of what there is */
    int mirror;                         /* NIB_SIDES | NIB_ENDS: it is also drawn on the other side */
} PlaneLook;
extern PlaneLook plane_look;

/* was: how it was before what is done now, that is one step to undo. */
typedef void (*PlaneChange)(int id, Nib *was);
void nib_plane(Rect r, u32 me, int id, Nib **nib, PlaneChange change);
bool nib_plane_some(int id);            /* nodes are chosen */
void nib_plane_drop(int id, Nib **nib, PlaneChange change);      /* those go */
/* The pieces of what is chosen add or take out; false when nothing is. */
bool nib_plane_takes(int id, Nib **nib, bool takes, PlaneChange change);

#endif
