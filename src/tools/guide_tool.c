/* Guides drawn with the mouse: lines at any angle, circles and arcs by their radius. */
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "canvas/snap.h"
#include "i18n/lang.h"
#include "tools/tool.h"
#include "ui/widgets.h"

static int kind;                                        /* line, circle, arc */
static double angle = 45, radius = 200, sweep = 90;     /* what a click alone puts */

static void down(const ToolEvent *e, void *user)
{
    (void)user;
    const Canvas *c = project_canvas();
    float x = e->x, y = e->y;
    if (!c) return;
    if (!e->alt) snap_point(c, view_reach(assist.range), &x, &y);
    snap_release();
    Guide g = { .shape = kind ? GUIDE_ARC : GUIDE_ANGLED, .x = x == e->x ? floor(x + .5) : x, .y = y == e->y ? floor(y + .5) : y, .angle = angle, .radius = radius, .sweep = kind == 2 ? sweep : 360 };
    if (kind == 2) g.angle = angle - sweep / 2;
    guides_pull(g, kind ? PART_BODY : PART_TURN);
}

static float options(Rect r, void *user)
{
    (void)user;
    const Project *p = project_current();
    float y = r.y0;
    const char *names[] = { tr("guide.line"), tr("guide.circle"), tr("guide.arc") };
    segments(ui_id("kind", 0), cut_top(&r, dp(BUTTON_H)), names, 3, &kind, 0);
    cut_top(&r, dp(ROW_GAP));
    if (kind != 1) {
        number_field(ui_id("angle", 0), labelled(&r, tr("guide.angle"), 90), &angle, -360, 360, 1, "\xC2\xB0");
        cut_top(&r, dp(ROW_GAP));
    }
    if (kind && p) {
        double k = unit_px(p->unit, p->dpi), v = radius / k;
        if (number_field(ui_id("radius", 0), labelled(&r, tr("guide.radius"), 90), &v, 1 / k, CANVAS_MOST / k, unit_decimals(p->unit), unit_names[p->unit])) radius = v * k;
        cut_top(&r, dp(ROW_GAP));
    }
    if (kind == 2) {
        number_field(ui_id("sweep", 0), labelled(&r, tr("guide.sweep"), 90), &sweep, 1, 359, 1, "\xC2\xB0");
        cut_top(&r, dp(ROW_GAP));
    }
    toggle(ui_id("snap", 0), cut_top(&r, dp(20)), tr("magnet.on"), &assist.snap);
    toggle(ui_id("strokes", 0), cut_top(&r, dp(20)), tr("magnet.strokes"), &assist.strokes);
    cut_top(&r, dp(8));
    cut_top(&r, draw_paragraph(r, TEXT_SMALL, theme.muted, tr(kind ? "tool.guide.hint.arc" : "tool.guide.hint.line"), true));
    return r.y0 - y;
}

void tool_guide_register(void)
{
    tool_add(&(Tool){ .id = "guide", .name = "tool.guide", .icon = "guide-angle", .key = 'G', .cursor = CURSOR_CROSS, .down = down, .options = options });
}
