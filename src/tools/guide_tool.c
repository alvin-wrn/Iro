/* Guides drawn with the mouse, in the ways that draft.h knows. */
#include "canvas/assist.h"
#include "canvas/draft.h"
#include "i18n/lang.h"
#include "tools/tool.h"
#include "ui/widgets.h"

typedef enum { LINE, CIRCLE, ARC, CURVE, KINDS } Kind;
static int kind, way[KINDS];

/* The ways of each one: how many, the first one, and what they are called. */
static const struct { const char *name; int n; DraftWay first; const char *ways[3]; } kinds[KINDS] = {
    { "guide.line", 1, DRAFT_LINE, { "guide.way.line" } },
    { "guide.circle", 3, DRAFT_CIRCLE, { "guide.way.center", "guide.way.two", "guide.way.three" } },
    { "guide.arc", 2, DRAFT_ARC_3, { "guide.way.three", "guide.way.center" } },
    { "guide.curve", 3, DRAFT_THROUGH, { "guide.curve.through", "guide.curve.smooth", "guide.curve.bezier" } },
};
static const char *const hints[DRAFT_WAYS] = { "guide.hint.line", "guide.hint.circle", "guide.hint.circle2", "guide.hint.circle3", "guide.hint.arc3", "guide.hint.arc", "guide.hint.through", "guide.hint.smooth", "guide.hint.bezier" };

static DraftWay now(void) { return (DraftWay)((int)kinds[kind].first + way[kind]); }

static void down(const ToolEvent *e, void *user) { (void)e; (void)user; draft_down(now()); }
static void move(const ToolEvent *e, void *user) { (void)e; (void)user; draft_move(); }
static void up(const ToolEvent *e, void *user) { (void)e; (void)user; draft_up(); }
static void over(const ToolEvent *e, bool here, void *user) { (void)e; (void)user; draft_draw(here); }
static void leave(void *user) { (void)user; draft_end(false); }

static float options(Rect r, void *user)
{
    (void)user;
    float y = r.y0;
    const char *names[KINDS], *ways[3];
    for (int i = 0; i < KINDS; i++) names[i] = tr(kinds[i].name);
    if (segments(ui_id("kind", 0), cut_top(&r, dp(BUTTON_H)), names, KINDS, &kind, 0)) draft_end(false);
    cut_top(&r, dp(ROW_GAP));
    if (kinds[kind].n > 1) {
        for (int i = 0; i < kinds[kind].n; i++) ways[i] = tr(kinds[kind].ways[i]);
        for (int i = 0; i < kinds[kind].n; i++) if (choice_row(ui_id("way", i), cut_top(&r, dp(ROW_H)), ways[i], NULL, way[kind] == i)) { way[kind] = i; draft_end(false); ui_dirty_all(); }
        cut_top(&r, dp(ROW_GAP));
    }
    cut_top(&r, draw_paragraph(r, TEXT_SMALL, theme.muted, tr(hints[now()]), true));
    cut_top(&r, dp(8));
    toggle(ui_id("snap", 0), cut_top(&r, dp(20)), tr("magnet.on"), &assist.snap);
    toggle(ui_id("strokes", 0), cut_top(&r, dp(20)), tr("magnet.strokes"), &assist.strokes);
    return r.y0 - y;
}

void tool_guide_register(void)
{
    tool_add(&(Tool){ .id = "guide", .name = "tool.guide", .icon = "guide-angle", .key = 'G', .cursor = CURSOR_CROSS, .down = down, .move = move, .up = up, .over = over, .leave = leave, .options = options });
}
