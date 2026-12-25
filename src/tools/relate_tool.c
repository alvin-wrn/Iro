/* Ties two things by clicking them on the canvas: guides, their ends and their middles, and the
   references that are seen, of the background and of the layers. Only what makes sense lights up. */
#include "canvas/aims.h"
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "canvas/ties.h"
#include "doc/edit.h"
#include "doc/refs.h"
#include "i18n/lang.h"
#include "tools/sections.h"
#include "tools/tool.h"
#include "ui/values.h"

/* A tool for each kind of relation: dimensions first, and then what has no number. */
static const struct { RelationKind kind; const char *id, *icon, *name; int key; bool apart; } all[] = {
    { REL_DISTANCE, "relate", "dimension", "relation.distance", 'D', true }, { REL_ANGLE, "relate-angle", "angle", "relation.angle", 0, false },
    { REL_JOIN, "relate-coincident", "coincident", "relation.coincident", 0, true }, { REL_PARALLEL, "relate-parallel", "parallel", "relation.parallel", 0, false },
    { REL_SQUARE, "relate-perpendicular", "perpendicular", "relation.perpendicular", 0, false }, { REL_TANGENT, "relate-tangent", "tangent", "relation.tangent", 0, false },
    { REL_EQUAL, "relate-equal", "equal", "relation.equal", 0, false },
};

static RelationKind kind;               /* that of the one in use */
static bool entered, asked;             /* asked: from outside, with what was chosen there */

void tool_relate(int which)
{
    int n = ties.n;                     /* the tool that is left lets go of what it had */
    asked = !entered;
    for (int i = 0; i < COUNT(all); i++) if ((int)all[i].kind == which) tool_choose(all[i].id);
    if (asked) ties.n = n;
}
/* The same line twice is how long it is. */
static bool whole_line(const Aim *a) { return a->end.kind == END_GUIDE && !a->end.part && a->g.shape == GUIDE_LINE && a->g.length; }
static bool long_(const Aim *a) { return kind == REL_DISTANCE && ties.n == 1 && whole_line(a) && ties.pick[0].kind == END_GUIDE && ties.pick[0].id == a->end.id && !ties.pick[0].part; }

static bool good(const Canvas *c, const Aim *a)
{
    if (!ties.n || ties.n == 2) return a->line || kind == REL_DISTANCE || kind == REL_JOIN || kind == REL_TANGENT || kind == REL_PARALLEL;
    return long_(a) || ties_join(project_current(), c, kind, ties.pick[0], a->end);
}

static bool under(const Canvas *c, Aim *a) { return aims_at(c, project_current()->aspect, dp(9), good, a); }

static void down(const ToolEvent *e, void *user)
{
    (void)e;
    const Canvas *c = project_canvas();
    Aim a;
    kind = (RelationKind)(intptr_t)user;
    if (!c) return;
    if (!under(c, &a)) { ties.n = 0; ui_dirty_all(); return; }
    bool length = long_(&a);
    if (ties.n == 2) ties.n = 0;
    if (length) ties.pick[0].part = KEY_START;
    if (length) a.end.part = KEY_END;
    ties.pick[ties.n++] = a.end;
    ties.chosen = 0;
    if (ties.n == 2) { ties_add(project_current(), c, kind); ties.n = 0; }
    ui_dirty_all();
}

static void over(const ToolEvent *e, bool here, void *user)
{
    (void)e;
    const Canvas *c = project_canvas();
    kind = (RelationKind)(intptr_t)user;
    const double aspect = project_current()->aspect;
    char s[120], t[200];
    Aim a;
    if (!entered) {
        if (!asked && ties.n == 2 && ties_can(project_current(), c, kind)) ties_add(project_current(), c, kind);        /* both were chosen already */
        if (!asked) ties.n = 0;
        asked = false;
        entered = true; assist.guides = assist.ties = true;
        ui_dirty_all();
    }
    ties.relating = true;
    if (!ui_focus() && ties.n && ui_key_hit(VK_ESCAPE)) { ties.n = 0; ui_dirty_all(); }
    for (int i = 0; i < ties.n; i++) if (aims_find(c, aspect, &ties.pick[i], &a)) aims_mark(&a, aspect, theme.accent);
    if (!here) return;
    if (!under(c, &a)) { guides_label(tr(ties.n == 1 ? "relate.second" : "relate.first")); return; }
    aims_mark(&a, aspect, theme.text);
    ties_name(c, &a.end, s, sizeof s);
    if (long_(&a)) snprintf(t, sizeof t, "%s: %s", tr("guide.length"), s); else snprintf(t, sizeof t, "%s", s);
    guides_label(t);
}

static void leave(void *user)
{
    (void)user;
    entered = ties.relating = false;
    ties.n = 0;
}

/* What is hidden cannot be clicked: here it is shown without going to the list of layers. */
static void refs(Rect *r, const char *key, u32 layer, int marks)
{
    bool on = marks != 0;
    if (toggle(ui_id(key, 0), cut_top(r, dp(20)), tr(key), &on)) edit_do((Edit){ .kind = EDIT_NODE_REFS, .node = layer, .a = on ? REFS_ALL : 0 });
}

static float options(Rect r, void *user)
{
    const Canvas *c = project_canvas();
    const bool distance = (RelationKind)(intptr_t)user == REL_DISTANCE;
    const char *ways[TIE_WAYS] = { tr("relate.both"), "X", "Y", tr("relate.straight") };
    float y = r.y0;
    if (distance) { segments(ui_id("way", 0), cut_top(&r, dp(ROW_H)), ways, TIE_WAYS, &ties.way, 0); cut_top(&r, dp(ROW_GAP)); }
    toggle(ui_id("seen", 0), cut_top(&r, dp(20)), tr("relation.seen"), &assist.ties);
    if ((RelationKind)(intptr_t)user == REL_ANGLE) { cut_top(&r, dp(ROW_GAP)); dropdown(ui_id("unit", 0), labelled(&r, tr("relation.unit"), 84), angle_units, ANGLE_UNITS, NULL, &assist.angle_unit); }
    if (c && section(&r, "refs")) { refs(&r, "refs.canvas", 0, c->marks); refs(&r, "refs.layer", canvas_layer(c)->id, canvas_layer(c)->marks); }
    section_help(&r, distance ? "relate.hint.distance" : "relate.hint");
    return r.y0 - y;
}

void tool_relate_register(void)
{
    for (int i = 0; i < COUNT(all); i++) {
        Tool t = { .family = TOOLS_GUIDES, .apart = all[i].apart, .key = all[i].key, .cursor = CURSOR_CROSS, .down = down, .over = over, .leave = leave, .options = options, .user = (void *)(intptr_t)all[i].kind };
        snprintf(t.id, sizeof t.id, "%s", all[i].id);
        snprintf(t.name, sizeof t.name, "%s", all[i].name);
        snprintf(t.icon, sizeof t.icon, "%s", all[i].icon);
        tool_add(&t);
    }
}
