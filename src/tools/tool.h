/* What the mouse does on the canvas. */
#ifndef IRO_TOOLS_TOOL_H
#define IRO_TOOLS_TOOL_H

#include "core/base.h"
#include "doc/nib.h"
#include "ui/ui.h"

typedef struct {
    float x, y;                 /* in the picture, in pixels */
    float sx, sy;               /* on the window */
    bool shift, ctrl, alt;
    float pressure;             /* 0 to 1 */
    bool eraser;                /* it is the other end of the pen */
} ToolEvent;

/* What a tool is for. What the guides' do is never in the finished picture. */
typedef enum { TOOLS_IMAGE, TOOLS_VECTORS, TOOLS_CHOOSE, TOOLS_GUIDES, TOOLS_VIEW, TOOL_FAMILIES } ToolFamily;
extern const char *const tool_families[TOOL_FAMILIES];      /* keys of the language file */

typedef struct {
    char id[64];
    ToolFamily family;
    bool apart;                 /* in the bar, a little away from the one before: another part of its family */
    char name[64];              /* a key of the language file, or the text itself */
    char icon[256];
    int key;                    /* chosen with this key; 0 = none */
    Cursor cursor;
    void (*down)(const ToolEvent *e, void *user);
    void (*move)(const ToolEvent *e, void *user);       /* only between down and up */
    void (*up)(const ToolEvent *e, void *user);
    float (*options)(Rect r, void *user);               /* returns the height it used */
    float (*size)(void *user);  /* diameter of the circle at the pointer; NULL = none */
    /* the edge of the shape, as lines x0 y0 x1 y1 in halves of that; 0 = only the circle */
    int (*outline)(void *user, const float (**to)[4]);
    void (*resize)(void *user, float size);             /* Alt and the right button; NULL = it has no size */
    void (*over)(const ToolEvent *e, bool here, void *user);        /* draws over the picture; here: the pointer is on it */
    void (*leave)(void *user);  /* another one was chosen, or the canvas is not seen any more */
    void *user;
    bool every;                 /* it wants all the places the mouse went through, and not only where it is */
    const void *owner;
} Tool;

void tool_add(const Tool *t);  /* after the last one of its family */
void tools_remove_owner(const void *owner);
int tool_count(void);
const Tool *tool_at(int i);
const Tool *tool_current(void);
void tool_choose(const char *id);
void tool_rest(void);           /* there is no canvas in sight */
bool tool_key(int vk);          /* a tool was chosen, or its size changed with [ ] */

bool text_is_open(void);        /* a text is being written on the canvas */
bool pen_is_open(void);         /* and a curve is being drawn, node by node */
void pen_end(bool keep);
void tools_register(void);      /* those of Iro */
void tool_move_register(void);
void tool_select_register(void);
void tool_brushes_register(void);
void tool_brushes_keep(void);    /* as they are now, for the next time */
void tool_brush_shape(Nib *n, double reach, const char *name);        /* takes it, for the brush, or the eraser if it is that; and takes the tool */
void tool_guide_register(void);
void tool_relate_register(void);
void tool_relate(int kind);     /* takes the one of that kind of relation, with what is chosen already */
void tool_text_register(void);
void tool_shape_register(void);
void tool_pen_register(void);
void tool_node_register(void);
void tool_white_register(void);
void tool_view_register(void);
void tool_pick_color(float x, float y);         /* what is seen in that place of the picture becomes the colour in use */

#endif
