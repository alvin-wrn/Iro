/* Tools that look without changing anything: eyedropper, hand and zoom. */
#include "canvas/picture.h"
#include "i18n/lang.h"
#include "tools/color.h"
#include "tools/tool.h"
#include "ui/widgets.h"

void tool_pick_color(float x, float y)
{
    u32 c;
    if (project_canvas() && picture_pick(project_canvas(), (int)floorf(x), (int)floorf(y), &c)) color_set_rgb(c);
}
static void pick(const ToolEvent *e, void *user) { (void)user; tool_pick_color(e->x, e->y); }

static float px, py;
static void hand_down(const ToolEvent *e, void *user) { (void)user; px = e->sx; py = e->sy; }
static void hand_move(const ToolEvent *e, void *user)
{
    (void)user;
    view_pan(e->sx - px, e->sy - py);
    px = e->sx;
    py = e->sy;
}

static void zoom_down(const ToolEvent *e, void *user) { (void)user; view_zoom(e->alt ? 1 / 1.5f : 1.5f, e->sx, e->sy); }

static float hint(Rect r, const char *key) { return draw_paragraph(r, TEXT_SMALL, theme.muted, tr(key), true); }
static float pick_options(Rect r, void *user) { (void)user; return hint(r, "tool.eyedropper.hint"); }
static float hand_options(Rect r, void *user) { (void)user; return hint(r, "tool.hand.hint"); }

static float zoom_options(Rect r, void *user)
{
    (void)user;
    float y = r.y0;
    hint(r, "tool.zoom.hint");
    cut_top(&r, draw_paragraph(r, TEXT_SMALL, 0, tr("tool.zoom.hint"), false) + dp(8));
    Rect row = cut_top(&r, dp(BUTTON_H));
    float w = floorf((rect_w(row) - dp(4)) / 2);
    if (button(ui_id("fit", 0), cut_left(&row, w), tr("view.fit"), BUTTON_PLAIN, project_canvas() != NULL)) view_fit();
    cut_left(&row, dp(4));
    if (button(ui_id("one", 0), row, "100 %", BUTTON_PLAIN, project_canvas() != NULL)) view_actual_size();
    return r.y0 - y;
}

void tool_view_register(void)
{
    tool_add(&(Tool){ .id = "eyedropper", .family = TOOLS_VIEW, .name = "tool.eyedropper", .icon = "eyedropper", .key = 'I', .cursor = CURSOR_CROSS, .down = pick, .move = pick, .options = pick_options });
    tool_add(&(Tool){ .id = "hand", .family = TOOLS_VIEW, .name = "tool.hand", .icon = "hand", .key = 'H', .cursor = CURSOR_HAND, .down = hand_down, .move = hand_move, .options = hand_options });
    tool_add(&(Tool){ .id = "zoom", .family = TOOLS_VIEW, .name = "tool.zoom", .icon = "zoom", .key = 'Z', .cursor = CURSOR_CROSS, .down = zoom_down, .options = zoom_options });
}
