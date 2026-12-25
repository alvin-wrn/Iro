/* Ties two things by clicking them on the canvas: guides, their ends and their middles, and the
   references that are seen, of the background and of the layers. Only what makes sense lights up. */
#include "canvas/aims.h"
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "canvas/ties.h"
#include "doc/edit.h"
#include "doc/refs.h"
#include "i18n/lang.h"
#include "tools/tool.h"
#include "ui/widgets.h"

static int kind = REL_DISTANCE;
static bool entered, asked;             /* asked: from outside, with what was chosen there */

void tool_relate(int which, int slot)
{
    if (which >= 0) kind = which;
    ties.slot = slot;
    asked = !entered;
    tool_choose("relate");
}

/* The same line twice is how long it is. */
static bool whole_line(const Aim *a) { return a->end.kind == END_GUIDE && !a->end.part && a->g.shape == GUIDE_LINE && a->g.length; }
static bool long_(const Aim *a) { return kind == REL_DISTANCE && ties.n == 1 && ties.slot < 0 && whole_line(a) && ties.pick[0].kind == END_GUIDE && ties.pick[0].id == a->end.id && !ties.pick[0].part; }

static bool good(const Canvas *c, const Aim *a)
{
    if (ties.slot >= 0) return true;
    if (!ties.n || ties.n == 2) return a->line || kind == REL_DISTANCE || kind == REL_JOIN || kind == REL_TANGENT || kind == REL_PARALLEL;
    return long_(a) || ties_join(project_current(), c, (RelationKind)kind, ties.pick[0], a->end);
}

static bool under(const Canvas *c, Aim *a) { return aims_at(c, project_current()->aspect, dp(9), good, a); }

static void down(const ToolEvent *e, void *user)
{
    (void)e; (void)user;
    const Canvas *c = project_canvas();
    Aim a;
    if (!c) return;
    if (!under(c, &a)) { ties.n = 0; ties.slot = -1; ui_dirty_all(); return; }
    if (ties.slot >= 0) {
        int at = imin(ties.slot, ties.n);
        ties.pick[at] = a.end;
        ties.n = imax(ties.n, at + 1);
        ties.slot = ties.n < 2 ? 1 : -1;
        ui_dirty_all();
        return;
    }
    bool length = long_(&a);
    if (ties.n == 2) ties.n = 0;
    if (length) ties.pick[0].part = KEY_START;
    if (length) a.end.part = KEY_END;
    ties.pick[ties.n++] = a.end;
    ties.chosen = 0;
    if (ties.n == 2) { ties_add(project_current(), c, (RelationKind)kind); ties.n = 0; }
    ui_dirty_all();
}

static void over(const ToolEvent *e, bool here, void *user)
{
    (void)e; (void)user;
    const Canvas *c = project_canvas();
    const double aspect = project_current()->aspect;
    char s[120], t[200];
    Aim a;
    if (!entered) {
        if (!asked) ties.n = 0;
        asked = false;
        entered = true; assist.guides = assist.ties = true;
        ui_dirty_all();
    }
    ties.relating = true;
    if (!ui_focus() && ties.n && ui_key_hit(VK_ESCAPE)) { ties.n = 0; ties.slot = -1; ui_dirty_all(); }
    for (int i = 0; i < ties.n; i++) if (aims_find(c, aspect, &ties.pick[i], &a)) aims_mark(&a, aspect, theme.accent);
    if (!here) return;
    if (!under(c, &a)) { guides_label(tr(ties.n == 1 || ties.slot == 1 ? "relate.second" : "relate.first")); return; }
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
    ties.slot = -1;
}

/* What is hidden cannot be clicked: here it is shown without going to the list of layers. */
static void refs(Rect *r, const char *key, u32 layer, int marks)
{
    bool on = marks != 0;
    if (toggle(ui_id(key, 0), cut_top(r, dp(20)), tr(key), &on)) edit_do((Edit){ .kind = EDIT_NODE_REFS, .node = layer, .a = on ? REFS_ALL : 0 });
}

static float options(Rect r, void *user)
{
    (void)user;
    const Canvas *c = project_canvas();
    const char *ways[TIE_WAYS] = { tr("relate.both"), "X", "Y", tr("relate.straight") };
    float y = r.y0;
    int hit = ties_buttons(&r, kind);
    if (hit >= 0) { kind = hit; ties.n = 0; ties.slot = -1; ui_dirty_all(); }
    if (kind == REL_DISTANCE) { segments(ui_id("way", 0), cut_top(&r, dp(BUTTON_H)), ways, TIE_WAYS, &ties.way, 0); cut_top(&r, dp(ROW_GAP)); }
    cut_top(&r, draw_paragraph(r, TEXT_SMALL, theme.muted, tr(kind == REL_DISTANCE ? "relate.hint.distance" : "relate.hint"), true));
    cut_top(&r, dp(8));
    if (c) { refs(&r, "refs.canvas", 0, c->marks); refs(&r, "refs.layer", canvas_layer(c)->id, canvas_layer(c)->marks); }
    return r.y0 - y;
}

void tool_relate_register(void)
{
    tool_add(&(Tool){ .id = "relate", .family = TOOLS_GUIDES, .name = "tool.relate", .icon = "dimension", .key = 'D', .cursor = CURSOR_CROSS, .down = down, .over = over, .leave = leave, .options = options });
}
