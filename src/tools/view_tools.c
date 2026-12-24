/* Tools that look without changing anything: eyedropper, hand and zoom. */
#include "doc/document.h"
#include "i18n/lang.h"
#include "panels/canvas.h"
#include "tools/color.h"
#include "tools/tool.h"
#include "ui/widgets.h"

static void pick(const ToolEvent *e, void *user)
{
    u32 c;
    (void)user;
    if (doc_current() && doc_pick(doc_current(), (int)floorf(e->x), (int)floorf(e->y), &c) && c >> 24) color_set_rgb(c);
}

static float px, py;
static void hand_down(const ToolEvent *e, void *user) { (void)user; px = e->sx; py = e->sy; }
static void hand_move(const ToolEvent *e, void *user)
{
    (void)user;
    canvas_pan(e->sx - px, e->sy - py);
    px = e->sx;
    py = e->sy;
}

static void zoom_down(const ToolEvent *e, void *user) { (void)user; canvas_zoom(e->alt ? 1 / 1.5f : 1.5f, e->sx, e->sy); }

static float hint(Rect r, const char *key) { return draw_paragraph(r, TEXT_BODY, theme.muted, tr(key), true); }
static float pick_options(Rect r, void *user) { (void)user; return hint(r, "tool.eyedropper.hint"); }
static float hand_options(Rect r, void *user) { (void)user; return hint(r, "tool.hand.hint"); }

static float zoom_options(Rect r, void *user)
{
    (void)user;
    float y = r.y0;
    hint(r, "tool.zoom.hint");
    cut_top(&r, draw_paragraph(r, TEXT_BODY, 0, tr("tool.zoom.hint"), false) + dp(12));
    Rect row = cut_top(&r, dp(32));
    float w = floorf((rect_w(row) - dp(8)) / 2);
    if (button(ui_id("fit", 0), cut_left(&row, w), tr("view.fit"), BUTTON_PLAIN, doc_current() != NULL)) canvas_fit();
    cut_left(&row, dp(8));
    if (button(ui_id("one", 0), row, "100 %", BUTTON_PLAIN, doc_current() != NULL)) canvas_actual_size();
    return r.y0 - y;
}

void tool_view_register(void)
{
    tool_add(&(Tool){ .id = "eyedropper", .name = "tool.eyedropper", .icon = "eyedropper", .key = 'I', .cursor = CURSOR_CROSS, .down = pick, .move = pick, .options = pick_options });
    tool_add(&(Tool){ .id = "hand", .name = "tool.hand", .icon = "hand", .key = 'H', .cursor = CURSOR_HAND, .down = hand_down, .move = hand_move, .options = hand_options });
    tool_add(&(Tool){ .id = "zoom", .name = "tool.zoom", .icon = "zoom", .key = 'Z', .cursor = CURSOR_CROSS, .down = zoom_down, .options = zoom_options });
}
