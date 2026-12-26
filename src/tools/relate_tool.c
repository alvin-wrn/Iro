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
/* A distance or an angle is seen before it is there, and goes with the pointer until it is clicked:
   where it is left says which of the four angles, or whether it goes sideways, downwards or straight. */
static bool number(void) { return kind == REL_DISTANCE || kind == REL_ANGLE; }

/* What it would be with what is chosen and that, or without that. */
static bool plan(const Canvas *c, const End *with, Relation *r)
{
    const End *a = &ties.pick[0], *b = ties.n > 1 ? &ties.pick[1] : with;
    return ties.n && ties_aim(project_current(), c, kind, a, b, r);
}

static bool good(const Canvas *c, const Aim *a)
{
    Relation r;
    if (!ties.n || ties.n == 2) return a->line || kind == REL_DISTANCE || kind == REL_JOIN || kind == REL_TANGENT || kind == REL_PARALLEL;
    return number() ? ties_aim(project_current(), c, kind, &ties.pick[0], &a->end, &r) : ties_join(project_current(), c, kind, ties.pick[0], a->end);
}

static bool under(const Canvas *c, Aim *a) { return aims_at(c, project_current()->aspect, dp(9), good, a); }

static bool same_end(const End *a, const End *b) { return a->kind == b->kind && a->id == b->id && a->part == b->part; }

static void put(const Relation *r, const char *typed)
{
    ties_put(r, typed);
    ties.n = 0;
    ties.placing = false;
    ui_dirty_all();
}

static void down(const ToolEvent *e, void *user)
{
    (void)e;
    const Canvas *c = project_canvas();
    Aim a;
    Relation r;
    kind = (RelationKind)(intptr_t)user;
    if (!c) return;
    ties.chosen = 0;
    ui_dirty_all();
    if (number() && ties.n == 2) { if (plan(c, NULL, &r)) put(&r, ""); else ties.n = 0; return; }
    /* the same line again, or nowhere: how long it is */
    bool any = under(c, &a);
    if (ties.n == 1 && kind == REL_DISTANCE && (!any || same_end(&a.end, &ties.pick[0]))) { if (plan(c, NULL, &r)) put(&r, ""); else if (!any) ties.n = 0; return; }
    if (!any) { ties.n = 0; return; }
    if (ties.n == 2) ties.n = 0;
    ties.pick[ties.n++] = a.end;
    if (ties.n < 2) return;
    if (!number()) { ties_add(project_current(), c, kind); ties.n = 0; return; }
    if (kind == REL_DISTANCE && ties.way == TIE_BOTH && ties_join(project_current(), c, kind, ties.pick[0], ties.pick[1])) { ties_add(project_current(), c, kind); ties.n = 0; }
}

/* It is taken as it is with Enter, and with a number as that number. */
static bool written(const Relation *r)
{
    if (ui_focus()) return false;
    if (ui_key_hit(VK_RETURN)) { put(r, ""); return true; }
    if (!in.text[0] || !strchr("0123456789.,-(", in.text[0])) return false;
    char s[64];
    snprintf(s, sizeof s, "%s", in.text);
    in.text[0] = 0;
    put(r, s);
    return true;
}

static void over(const ToolEvent *e, bool here, void *user)
{
    (void)e;
    const Project *p = project_current();
    const Canvas *c = project_canvas();
    kind = (RelationKind)(intptr_t)user;
    const double aspect = p->aspect;
    char s[120], t[200];
    Relation r;
    Aim a;
    if (!entered) {
        if (!asked && ties.n == 2 && ties_can(p, c, kind)) ties_add(p, c, kind);        /* both were chosen already */
        if (!asked) ties.n = 0;
        asked = false;
        entered = true; assist.guides = assist.ties = true;
        ui_dirty_all();
    }
    ties.relating = true;
    if (!ui_focus() && ties.n && ui_key_hit(VK_ESCAPE)) { ties.n--; ui_dirty_all(); }
    for (int i = 0; i < ties.n; i++) if (aims_find(c, aspect, &ties.pick[i], &a)) aims_mark(&a, aspect, theme.accent);
    ties.placing = number() && ties.n && here;
    if (!here) return;
    bool any = !(number() && ties.n == 2) && under(c, &a), again = any && ties.n == 1 && same_end(&a.end, &ties.pick[0]);
    if (number() && ties.n && plan(c, any && !again ? &a.end : NULL, &r)) {
        ties_preview(p, c, &r);
        if (any && !again) aims_mark(&a, aspect, theme.text);
        if (written(&r)) return;
        if (any && !again) guides_label(ties_name(c, &a.end, s, sizeof s));
        return;
    }
    if (!any) { guides_label(tr(ties.n == 1 ? "relate.second" : "relate.first")); return; }
    aims_mark(&a, aspect, theme.text);
    snprintf(t, sizeof t, "%s", ties_name(c, &a.end, s, sizeof s));
    guides_label(t);
}

static void leave(void *user)
{
    (void)user;
    entered = ties.relating = ties.placing = false;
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
    const char *ways[TIE_WAYS] = { tr("relate.pointer"), tr("relate.both"), "X", "Y", tr("relate.straight") };
    float y = r.y0;
    if (distance) { segments(ui_id("way", 0), cut_top(&r, dp(ROW_H)), ways, TIE_WAYS, &ties.way, 0); cut_top(&r, dp(ROW_GAP)); }
    toggle(ui_id("seen", 0), cut_top(&r, dp(20)), tr("relation.seen"), &assist.ties);
    if ((RelationKind)(intptr_t)user == REL_ANGLE) { cut_top(&r, dp(ROW_GAP)); dropdown(ui_id("unit", 0), labelled(&r, tr("relation.unit"), 84), angle_units, ANGLE_UNITS, NULL, &assist.angle_unit); }
    if (c && section(&r, "refs")) { refs(&r, "refs.canvas", 0, c->marks); refs(&r, "refs.layer", canvas_layer(c)->id, canvas_layer(c)->marks); }
    section_help(&r, distance ? "relate.hint.distance" : (RelationKind)(intptr_t)user == REL_ANGLE ? "relate.hint.angle" : "relate.hint");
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
