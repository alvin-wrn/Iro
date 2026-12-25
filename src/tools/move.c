/* Moves what the active layer has. The magnet acts on its sides and its middle. */
#include "canvas/assist.h"
#include "canvas/snap.h"
#include "canvas/view.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "i18n/lang.h"
#include "tools/links.h"
#include "tools/sections.h"
#include "tools/tool.h"
#include "ui/values.h"

static struct { u32 layer, gesture; float x, y; int box[4]; bool known; } drag;

static void bounds(u32 layer, const int box[4])
{
    if (layer != drag.layer) return;
    memcpy(drag.box, box, sizeof drag.box);
    drag.known = box[2] > box[0];
}

static void down(const ToolEvent *e, void *user)
{
    (void)user;
    const Canvas *c = project_canvas();
    if (!c) return;
    drag.layer = canvas_layer(c)->id;
    drag.gesture = ui_gesture();
    drag.known = false;
    drag.x = e->x;
    drag.y = e->y;
    paint_bounds(bounds);
}

static void move(const ToolEvent *e, void *user)
{
    (void)user;
    const Canvas *c = project_canvas();
    if (!c || canvas_layer(c)->id != drag.layer) return;
    double dx = e->x - drag.x, dy = e->y - drag.y;
    if (e->shift) { if (fabs(dx) > fabs(dy)) dy = 0; else dx = 0; }
    snap_ignore_layer(drag.layer);
    if (drag.known && !e->alt) snap_box(c, view_reach(assist.range), drag.box, &dx, &dy);
    snap_ignore_layer(0);
    edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = drag.layer, .a = (int)floor(dx + .5), .b = (int)floor(dy + .5), .gesture = drag.gesture });
}

static float options(Rect r, void *user)
{
    (void)user;
    float y = r.y0;
    section_magnet(&r);
    section_help(&r, "tool.move.hint");
    cut_top(&r, dp(8));
    link_follow(&r);
    return r.y0 - y;
}

void tool_move_register(void)
{
    tool_add(&(Tool){ .id = "move", .family = TOOLS_CHOOSE, .name = "tool.move", .icon = "move", .key = 'V', .cursor = CURSOR_MOVE, .down = down, .move = move, .options = options });
}
