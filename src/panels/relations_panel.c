/* What ties guides, layers and the origin of the canvas, and how the active layer shows another. */
#include "app/commands.h"
#include "canvas/assist.h"
#include "canvas/ties.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "script/session.h"
#include "tools/tool.h"
#include "ui/widgets.h"

static Scroll scroll;

static void title(Rect *c, const char *key)
{
    draw_text(cut_top(c, dp(18)), ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, theme.text, tr(key));
    cut_top(c, dp(2));
}

typedef VEC(const char *) Names;

/* ---- tying two ---- */

/* Which of its nine points: a corner, the middle of a side or that of all of it. */
static void point_of(Rect r, int which)
{
    End *e = &ties.pick[which];
    int base = e->kind == END_LAYER, now = e->kind == END_ORIGIN ? 0 : e->part - base;
    float s = floorf(rect_h(r) / 3);
    for (int i = 0; i < 9; i++) {
        Rect b = rect(r.x0 + s * (float)(i % 3), r.y0 + s * (float)(i / 3), s, s);
        Act a = ui_act(ui_id("point", which * 9 + i), b);
        draw_rect(rect_inset(b, dp(now == i ? 1 : 2)), dp(1), now == i ? theme.accent : a.hot ? theme.text : theme.press);
        if (!a.pressed) continue;
        if (!base) e->kind = i ? END_CANVAS : END_ORIGIN;
        e->part = i + base;
        ui_dirty_all();
    }
    ui_tip(ui_id("points", which), r, tr("relation.point"));
}

/* What is tied is picked on the canvas: with hundreds of guides no list would do. */
static void slot(Rect *c, const Canvas *cv, int which)
{
    char s[120] = "";
    Rect row = labelled(c, tr(which ? "relation.to" : "relation.from"), 56);
    bool full = ties.n > which, on = ties.slot == which && ties.relating;
    if (full && ties.pick[which].kind != END_GUIDE) { point_of(cut_right(&row, dp(ROW_H)), which); cut_right(&row, dp(4)); }
    Act a = ui_act(ui_id("slot", which), row);
    draw_rect(row, dp(3), on ? theme.press : a.hot ? theme.hover : theme.raised);
    draw_icon(cut_right(&row, dp(22)), "aim", 14, on ? theme.accent : theme.muted);
    cut_left(&row, dp(7));
    if (full) ties_name(cv, &ties.pick[which], s, sizeof s);
    draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, full && !on ? theme.text : theme.muted, on || !full ? tr("relate.choose") : s);
    if (a.clicked) tool_relate(-1, on ? -1 : which);
}

static void tying(Rect *c, const Project *p, const Canvas *cv)
{
    End a, b;
    ties_pair(cv, &a, &b);              /* those that are not there any more go */
    slot(c, cv, 0);
    slot(c, cv, 1);
    int hit = ties_buttons(c, -1);
    if (hit < 0) return;
    /* with both, at once; otherwise they are asked for on the canvas */
    if (ties_can(p, cv, (RelationKind)hit)) { ties.slot = -1; ties_add(p, cv, (RelationKind)hit); }
    else { if (ties.n == 2) ties.n = 0; tool_relate(hit, -1); }
}
/* ---- those there are ---- */

static void one(Rect *c, const Project *p, const Canvas *cv, const Relation *r)
{
    char a[120], b[120], both[260], s[256], to[256];
    Rect all = cut_top(c, dp(ROW_H * 2)), row = all;
    cut_top(c, dp(4));
    Act act = ui_act(ui_id("row", (int)r->id), (Rect){ all.x0, all.y0, all.x1 - dp(ROW_H), all.y0 + dp(ROW_H) });
    bool on = ties.chosen == r->id, bad = ties_blamed(r->id);
    if (on || act.hot) draw_rect(all, dp(3), on ? theme.raised : color_mix(theme.surface, theme.raised, .5f));
    if (act.pressed) { ties.chosen = on ? 0 : r->id; ui_dirty_all(); }
    Rect top = cut_top(&row, dp(ROW_H));
    if (small_button(ui_id("delete", (int)r->id), cut_right(&top, dp(ROW_H)), "clear", tr("relation.delete"), true)) edit_do((Edit){ .kind = EDIT_RELATION_DELETE, .a = (int)r->id });
    draw_icon(cut_left(&top, dp(ROW_H)), ties_icon(cv, r), 14, bad ? theme.danger : theme.accent);
    snprintf(both, sizeof both, "%s, %s", ties_name(cv, &r->a, a, sizeof a), ties_name(cv, &r->b, b, sizeof b));
    draw_text(top, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, bad ? theme.danger : theme.text, both);
    cut_left(&row, dp(ROW_H));
    if (r->kind != REL_DISTANCE && r->kind != REL_ANGLE) {
        static const char *const keys[REL_KINDS] = { "", "", "relation.parallel", "relation.perpendicular", "relation.tangent", "relation.coincident", "relation.equal" };
        draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(strcmp(ties_icon(cv, r), "concentric") ? keys[r->kind] : "relation.concentric"));
        return;
    }
    cut_right(&row, dp(ROW_H));
    if (r->along) { draw_text(cut_left(&row, dp(16)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, r->along == ALONG_X ? "X" : "Y"); }
    snprintf(a, sizeof a, "d%d", host_dimension(p, r->id));
    Rect name = cut_left(&row, dp(26));
    field_name(name, a);
    draw_text(name, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.accent, a);
    ties_written(p, r, s, sizeof s);
    /* a formula is not dragged */
    if (rules_bind(p->rules, r->id, "value") < 0) {
        double v = r->value, step = r->kind == REL_ANGLE ? 1 : field_step(unit_decimals(p->unit)) * unit_px(p->unit, p->dpi);
        if (field_drag(ui_id("value", (int)r->id), row, &v, 0, r->kind == REL_ANGLE ? 180 : 1e6, step)) edit_do((Edit){ .kind = EDIT_RELATION_VALUE, .a = (int)r->id, .v = v });
    }
    str_copy(to, sizeof to, s);
    if (text_field(ui_id("value", (int)r->id), rect_inset(row, dp(1)), to, sizeof to, ALIGN_LEFT) && strcmp(s, to)) ties_write(p, r, to);
}

/* ---- a layer that shows another ---- */

static void send(const Layer *l, const Live *v, bool dragged) { edit_do((Edit){ .kind = EDIT_LAYER_LIVE, .a = 1, .layer = l->id, .live = *v, .gesture = dragged ? ui_gesture() : 0 }); }

static void showing(Rect *c, const Project *p, const Canvas *cv, const Layer *l)
{
    static Live v;
    static u32 of;
    int from = canvas_find_layer(cv, l->live.of);
    if (from < 0) {
        Rect row = cut_top(c, dp(BUTTON_H));
        float half = floorf((rect_w(row) - dp(4)) / 2);
        if (button(ui_id("copy", 0), cut_left(&row, half), tr("live.copy"), BUTTON_PLAIN, true)) command_run("layer.live");
        cut_left(&row, dp(4));
        if (button(ui_id("mirror", 0), row, tr("live.mirror"), BUTTON_PLAIN, true)) command_run("layer.mirror");
        cut_top(c, dp(ROW_GAP));
        cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.muted, tr("live.hint"), true));
        return;
    }
    if (of != l->id || !in.down[MOUSE_LEFT]) { v = l->live; of = l->id; }
    Rect row = labelled(c, tr("live.shows"), 72);
    if (choice_row(ui_id("source", 0), row, cv->layer.v[from].name, NULL, false)) edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = l->live.of });

    /* mirrored in a guide, that says everything else */
    Names names = { 0 };
    VEC(u32) ids = { 0 };
    char (*text)[80] = mem_alloc((size_t)(cv->guide.n + 1) * sizeof *text);
    int at = 0;
    vec_push(&names, tr("links.none"));
    vec_push(&ids, 0);
    for (int i = 0; i < cv->guide.n; i++) {
        End e = { .kind = END_GUIDE, .id = cv->guide.v[i].id };
        if (cv->guide.v[i].shape != GUIDE_LINE) continue;
        if (e.id == v.axis) at = names.n;
        vec_push(&names, ties_name(cv, &e, text[i], sizeof text[i]));
        vec_push(&ids, e.id);
    }
    if (dropdown(ui_id("axis", 0), labelled(c, tr("live.axis"), 72), names.v, names.n, NULL, &at)) { v.axis = ids.v[at]; send(l, &v, false); }
    mem_free(text);
    vec_free(&names);
    vec_free(&ids);
    if (!v.axis) {
        double k = unit_px(p->unit, p->dpi), most = CANVAS_MOST * 2 / k, x = v.x / k, y = v.y / k, size = v.size * 100;
        int d = unit_decimals(p->unit);
        if (toggle(ui_id("flip", 0), cut_top(c, dp(20)), tr("live.flip"), &v.flip)) send(l, &v, false);
        cut_top(c, dp(ROW_GAP));
        row = labelled(c, tr("live.apart"), 72);
        float half = floorf((rect_w(row) - dp(4)) / 2);
        bool set = number_field(ui_id("x", 0), cut_left(&row, half), &x, -most, most, d, unit_names[p->unit]);
        if (set) v.x = x * k;
        cut_left(&row, dp(4));
        if (number_field(ui_id("y", 0), row, &y, -most, most, d, unit_names[p->unit])) { v.y = y * k; set = true; }
        if (set) send(l, &v, false);
        bool moved = slider(ui_id("turn", 0), cut_top(c, dp(ROW_H)), tr("transform.angle"), &v.angle, -180, 180, 1, "\xC2\xB0");
        cut_top(c, dp(ROW_GAP));
        if (slider(ui_id("size", 0), cut_top(c, dp(ROW_H)), tr("live.size"), &size, 1, 400, 1.5, " %")) { v.size = size / 100; moved = true; }
        cut_top(c, dp(ROW_GAP));
        if (moved) send(l, &v, true);
    }
    if (button(ui_id("own", 0), cut_top(c, dp(BUTTON_H)), tr("live.own"), BUTTON_PLAIN, true)) command_run("layer.raster");
    cut_top(c, dp(ROW_GAP));
}

static void draw(Rect r, void *user)
{
    (void)user;
    const Project *p = project_current();
    const Canvas *cv = project_canvas();
    if (!cv) return;
    r = rect_inset(r, dp(8));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0;
    title(&c, "relation.new");
    tying(&c, p, cv);
    cut_top(&c, dp(4));
    title(&c, "panel.relations");
    if (!cv->relation.n) cut_top(&c, draw_paragraph(c, TEXT_SMALL, theme.muted, tr("relation.hint"), true));
    for (int i = 0; i < cv->relation.n; i++) one(&c, p, cv, &cv->relation.v[i]);
    cut_top(&c, dp(ROW_GAP));
    toggle(ui_id("seen", 0), cut_top(&c, dp(20)), tr("relation.seen"), &assist.ties);
    cut_top(&c, dp(ROW_GAP));
    dropdown(ui_id("unit", 0), labelled(&c, tr("relation.unit"), 90), angle_units, ANGLE_UNITS, NULL, &assist.angle_unit);
    cut_top(&c, dp(8));
    title(&c, "live");
    showing(&c, p, cv, canvas_layer(cv));
    cut_top(&c, dp(8));
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}

void panel_relations_register(void)
{
    panel_add(&(Panel){ .id = "relations", .works = true, .title = "panel.relations", .icon = "relations", .home = HOME_RIGHT, .size = 256, .draw = draw });
}
