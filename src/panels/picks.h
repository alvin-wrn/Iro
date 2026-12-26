/* What is chosen in the list of layers: any number of layers, guides and groups. */
#ifndef IRO_PANELS_PICKS_H
#define IRO_PANELS_PICKS_H

#include "doc/document.h"

/* Follows the active layer and the guides that are chosen on the canvas; to be called before the others. */
void picks_tidy(const Canvas *c);
int picks_count(void);
bool picks_has(u32 id);
int picks_drawn(const Canvas *c, u32 **id);             /* layers and groups, without those inside of another one that is there too; mem_free */
/* That one alone; with the others, or not any more if it was; or all from the last one to it, as the list shows them. */
typedef enum { PICK_ONE, PICK_MORE, PICK_RANGE } PickHow;
void picks_choose(const Canvas *c, u32 id, PickHow how);

void picks_group(void);                 /* a new group with them */
void picks_ungroup(void);
void picks_delete(void);
void picks_move(u32 up, u32 before);    /* see EDIT_NODE_MOVE */
void picks_turn(bool lock, bool on);    /* hides or locks them */
u32 picks_group_id(const Canvas *c);    /* the only one, when it is a group; or 0 */

#endif
