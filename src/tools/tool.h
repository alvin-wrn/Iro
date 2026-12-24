/* What the mouse does on the canvas. */
#ifndef IRO_TOOLS_TOOL_H
#define IRO_TOOLS_TOOL_H

#include "core/base.h"
#include "ui/ui.h"

typedef struct {
    float x, y;                 /* in the picture, in pixels */
    float sx, sy;               /* on the window */
    bool shift, ctrl, alt;
} ToolEvent;

typedef struct {
    char id[64];
    char name[64];              /* a key of the language file, or the text itself */
    char icon[256];
    int key;                    /* chosen with this key; 0 = none */
    Cursor cursor;
    void (*down)(const ToolEvent *e, void *user);
    void (*move)(const ToolEvent *e, void *user);       /* only between down and up */
    void (*up)(const ToolEvent *e, void *user);
    float (*options)(Rect r, void *user);               /* returns the height it used */
    float (*size)(void *user);  /* diameter of the circle at the pointer; NULL = none */
    void (*resize)(void *user, float size);             /* Alt and the wheel; NULL = it has no size */
    void *user;
    const void *owner;
} Tool;

void tool_add(const Tool *t);
void tools_remove_owner(const void *owner);
int tool_count(void);
const Tool *tool_at(int i);
const Tool *tool_current(void);
void tool_choose(const char *id);
bool tool_key(int vk);          /* a tool was chosen, or its size changed with [ ] */

void tools_register(void);      /* those of Iro */
void tool_move_register(void);
void tool_brushes_register(void);
void tool_view_register(void);

#endif
