/* The workspace: panels that dock, share a group as tabs, sit side by side or
   one above another, or float.

   Changes asked for while views run are done before the next layout, so that no
   view ever sees the tree change under it. */
#ifndef IRO_DOCK_DOCK_H
#define IRO_DOCK_DOCK_H

#include "dock/tree.h"

void dock_layout(Rect area);            /* adds the views */
/* With no project there is no workspace: only one panel, if any, that can do
   without it. Opening one of those makes it that one. */
void dock_rest(u32 view);               /* instead of dock_layout; view: who draws it */
const char *dock_alone(void);           /* "" for none */
void dock_set_alone(const char *panel);
void dock_overlay(void);                /* and the guides shown while dragging */

void dock_open(const char *panel);      /* or brings it to the front */
void dock_close(const char *panel);
void dock_toggle(const char *panel);
void dock_float(const char *panel);     /* or docks it again */
bool dock_is_open(const char *panel);
bool dock_is_floating(const char *panel);
bool dock_is_visible(const char *panel);        /* open and in front of its group */
bool dock_empty(void);
void dock_default(void);                /* the arrangement for painting */
void dock_dirty(const char *panel);     /* its content changed */
const char *dock_context(void);         /* the tab whose menu is open */

void dock_save(JsonOut *w, const char *key);
void dock_load(const Json *j);
/* Panels nobody provides are kept until this, in case an extension still has to come. */
void dock_forget_unknown(void);

#endif
