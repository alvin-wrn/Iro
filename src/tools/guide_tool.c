/* Guides drawn with the mouse, in the ways that draft.h knows: a tool for lines, one for curves
   and one for shapes. */
#include "canvas/assist.h"
#include "canvas/draft.h"
#include "canvas/length.h"
#include "i18n/lang.h"
#include "tools/tool.h"
#include "ui/widgets.h"

typedef struct { const char *name, *hint; DraftWay way; } Way;
/* The kinds of a tool, and the ways of each kind. */
typedef struct { const char *name; int n; Way ways[3]; } Kind;
typedef struct { int n; Kind kinds[4]; int kind, way[4]; } Set;

static Set lines = { 1, { { "", 1, { { "guide.way.line", "guide.hint.line", DRAFT_LINE } } } }, 0, { 0 } };
static Set curves = { 1, { { "", 3, { { "guide.curve.through", "guide.hint.through", DRAFT_THROUGH }, { "guide.curve.smooth", "guide.hint.smooth", DRAFT_SMOOTH }, { "guide.curve.bezier", "guide.hint.bezier", DRAFT_BEZIER } } } }, 0, { 0 } };
static Set shapes = { 4, {
    { "guide.rectangle", 2, { { "guide.way.corners", "guide.hint.rectangle", DRAFT_RECT }, { "guide.way.middle", "guide.hint.rectangle", DRAFT_RECT_CENTER } } },
    { "guide.polygon", 1, { { "", "guide.hint.polygon", DRAFT_POLYGON } } },
    { "guide.circle", 3, { { "guide.way.center", "guide.hint.circle", DRAFT_CIRCLE }, { "guide.way.two", "guide.hint.circle2", DRAFT_CIRCLE_2 }, { "guide.way.three", "guide.hint.circle3", DRAFT_CIRCLE_3 } } },
    { "guide.arc", 2, { { "guide.way.three", "guide.hint.arc3", DRAFT_ARC_3 }, { "guide.way.center", "guide.hint.arc", DRAFT_ARC_CENTER } } },
}, 0, { 0 } };

static const Way *now(const Set *s) { return &s->kinds[s->kind].ways[s->way[s->kind]]; }

static void down(const ToolEvent *e, void *user) { (void)e; draft_down(now(user)->way); }
static void move(const ToolEvent *e, void *user) { (void)e; (void)user; draft_move(); }
static void up(const ToolEvent *e, void *user) { (void)e; (void)user; draft_up(); }
static void over(const ToolEvent *e, bool here, void *user) { (void)e; (void)user; draft_draw(here); }
static void leave(void *user) { (void)user; draft_end(false); }

static void flag(Rect *r, const char *key, bool *v) { toggle(ui_id(key, 0), cut_top(r, dp(20)), tr(key), v); }

static float options(Rect r, void *user)
{
    Set *s = user;
    const Project *p = project_current();
    const Kind *k = &s->kinds[s->kind];
    float y = r.y0;
    if (s->n > 1) {
        for (int i = 0; i < s->n; i += 2) {
            Rect row = cut_top(&r, dp(BUTTON_H));
            const char *names[2] = { tr(s->kinds[i].name), tr(s->kinds[i + 1].name) };
            int v = s->kind - i;
            if (segments(ui_id("kind", i), row, names, 2, &v, 0)) { s->kind = i + v; draft_end(false); }
            cut_top(&r, dp(ROW_GAP));
        }
    }
    if (k->n > 1) {
        for (int i = 0; i < k->n; i++) if (choice_row(ui_id("way", i), cut_top(&r, dp(ROW_H)), tr(k->ways[i].name), NULL, s->way[s->kind] == i)) { s->way[s->kind] = i; draft_end(false); ui_dirty_all(); }
        cut_top(&r, dp(ROW_GAP));
    }
    DraftWay way = now(s)->way;
    if (way == DRAFT_LINE) {
        flag(&r, "guide.endless", &draft.endless);
        if (!draft.endless) {
            flag(&r, "guide.chain", &draft.chain);
            flag(&r, "guide.fixed", &draft.fixed);
            if (draft.fixed && p) { cut_top(&r, dp(ROW_GAP)); length_field(ui_id("length", 0), labelled(&r, tr("guide.length"), 84), p, &draft.length, project_canvas() ? project_canvas()->w : 0, 1, 1e6); }
        }
        cut_top(&r, dp(ROW_GAP));
    }
    if (way == DRAFT_POLYGON) {
        double n = draft.sides;
        if (number_field(ui_id("sides", 0), labelled(&r, tr("guide.sides"), 84), &n, 3, 64, 0, "")) draft.sides = (int)n;
    }
    cut_top(&r, draw_paragraph(r, TEXT_SMALL, theme.muted, tr(now(s)->hint), true));
    cut_top(&r, dp(8));
    flag(&r, "guide.tie", &draft.tie);
    toggle(ui_id("snap", 0), cut_top(&r, dp(20)), tr("magnet.on"), &assist.snap);
    toggle(ui_id("strokes", 0), cut_top(&r, dp(20)), tr("magnet.strokes"), &assist.strokes);
    return r.y0 - y;
}

void tool_guide_register(void)
{
    Tool t = { .id = "guide-line", .family = TOOLS_GUIDES, .name = "tool.guide.line", .icon = "guide-line", .key = 'G', .cursor = CURSOR_CROSS, .down = down, .move = move, .up = up, .over = over, .leave = leave, .options = options, .user = &lines };
    tool_add(&t);
    t = (Tool){ .id = "guide-curve", .family = TOOLS_GUIDES, .name = "tool.guide.curve", .icon = "guide-curve", .key = 'P', .cursor = CURSOR_CROSS, .down = down, .move = move, .up = up, .over = over, .leave = leave, .options = options, .user = &curves };
    tool_add(&t);
    t = (Tool){ .id = "guide-shape", .family = TOOLS_GUIDES, .name = "tool.guide.shape", .icon = "guide-shape", .key = 'S', .cursor = CURSOR_CROSS, .down = down, .move = move, .up = up, .over = over, .leave = leave, .options = options, .user = &shapes };
    tool_add(&t);
}
