/* The brush and the eraser: the same tool with settings of its own each. */
#include "canvas/assist.h"
#include "canvas/snap.h"
#include "canvas/view.h"
#include "doc/paint.h"
#include "i18n/lang.h"
#include "tools/color.h"
#include "tools/tip_editor.h"
#include "tools/tool.h"
#include "ui/widgets.h"

typedef struct { double size, opacity, flow, spacing; bool erase, by_size, by_flow; BrushTip tip; } Settings;       /* by: what the pressure of a pen changes */

static Settings brush = { 24, 100, 60, 12, false, true, false, { 0 } };
static Settings eraser = { 48, 100, 100, 12, true, true, false, { 0 } };

/* The magnet also pulls the brush, if that was asked for. */
static void go(const ToolEvent *e)
{
    float x = e->x, y = e->y;
    if (assist.strokes && !e->alt && project_canvas()) snap_point(project_canvas(), view_reach(assist.range), &x, &y);
    paint_pressed(x, y, e->pressure);
}

static void down(const ToolEvent *e, void *user)
{
    const Settings *s = user;
    Brush b = {
        .color = color_rgb(), .size = (float)s->size, .tip = s->tip, .opacity = (float)s->opacity / 100,
        .flow = (float)s->flow / 100, .spacing = (float)s->spacing / 100, .erase = s->erase || e->eraser, .by_size = s->by_size, .by_flow = s->by_flow,
    };
    paint_begin(&b);
    go(e);
}

static void move(const ToolEvent *e, void *user) { (void)user; go(e); }
static void up(const ToolEvent *e, void *user) { (void)e; (void)user; paint_end(); }
static float size(void *user) { return (float)((const Settings *)user)->size; }


static void resize(void *user, float size)
{
    ((Settings *)user)->size = fclamp(floorf(size + .5f), 1, 1000);
    ui_dirty_all();
}

static float options(Rect r, void *user)
{
    Settings *s = user;
    float y = r.y0;
    struct { const char *key; double *v, lo, hi, curve; const char *unit; } rows[] = {
        { "brush.size", &s->size, 1, 1000, 2.5, " px" },
        { "brush.opacity", &s->opacity, 1, 100, 1, " %" },
        { "brush.flow", &s->flow, 1, 100, 1, " %" },
        { "brush.spacing", &s->spacing, 2, 100, 1, " %" },
    };
    for (int i = 0; i < COUNT(rows); i++) {
        slider(ui_id(rows[i].key, s->erase), cut_top(&r, dp(ROW_H)), tr(rows[i].key), rows[i].v, rows[i].lo, rows[i].hi, rows[i].curve, rows[i].unit);
        cut_top(&r, dp(ROW_GAP));
        if (!i) tip_editor(&r, s->erase, &s->tip);
    }
    cut_top(&r, dp(2));
    toggle(ui_id("by size", s->erase), cut_top(&r, dp(20)), tr("brush.by.size"), &s->by_size);
    toggle(ui_id("by flow", s->erase), cut_top(&r, dp(20)), tr("brush.by.flow"), &s->by_flow);
    return r.y0 - y;
}

void tool_brushes_register(void)
{
    brush.tip = eraser.tip = tip_like(TIP_MEDIUM);
    tool_add(&(Tool){ .id = "brush", .name = "tool.brush", .icon = "brush", .key = 'B', .cursor = CURSOR_NONE,
                      .down = down, .every = true, .move = move, .up = up, .options = options, .size = size, .resize = resize, .user = &brush });
    tool_add(&(Tool){ .id = "eraser", .name = "tool.eraser", .icon = "eraser", .key = 'E', .cursor = CURSOR_NONE,
                      .down = down, .every = true, .move = move, .up = up, .options = options, .size = size, .resize = resize, .user = &eraser });
}
