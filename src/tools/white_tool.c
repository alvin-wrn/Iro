/* What has to be white, or grey, is pointed at, and the layer takes its balance from
   there. Its pixels stay as they are: it is one of its effects. */
#include "doc/edit.h"
#include "i18n/lang.h"
#include "tools/tool.h"
#include "ui/widgets.h"

static double around = 2;

static void down(const ToolEvent *e, void *user)
{
    (void)user;
    const Canvas *c = project_canvas();
    if (!c || layer_still(canvas_layer(c))) return;
    edit_do((Edit){ .kind = EDIT_LAYER_WHITE, .a = (int)floorf(e->x), .b = (int)floorf(e->y), .c = (int)around, .gesture = ui_gesture() });
}

static float options(Rect r, void *user)
{
    (void)user;
    float y = r.y0;
    slider(ui_id("around", 0), cut_top(&r, dp(ROW_H)), tr("white.around"), &around, 1, 50, 2, " px");
    cut_top(&r, dp(ROW_GAP));
    if (button(ui_id("auto", 0), cut_top(&r, dp(BUTTON_H)), tr("white.auto"), BUTTON_PLAIN, project_canvas() != NULL)) edit_do((Edit){ .kind = EDIT_LAYER_WHITE });
    cut_top(&r, dp(8));
    cut_top(&r, draw_paragraph(r, TEXT_SMALL, theme.muted, tr("tool.white.hint"), true));
    return r.y0 - y;
}

void tool_white_register(void)
{
    tool_add(&(Tool){ .id = "white", .name = "tool.white", .icon = "white", .key = 'W', .cursor = CURSOR_CROSS, .down = down, .move = down, .options = options });
}
