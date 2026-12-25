#include "panels/tie_props.h"
#include "app/commands.h"
#include "canvas/assist.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "panels/fx_props.h"
#include "script/session.h"
#include "ui/values.h"

const Relation *tie_chosen(const Canvas *c)
{
    for (int i = 0; c && ties.chosen && i < c->relation.n; i++) if (c->relation.v[i].id == ties.chosen) return &c->relation.v[i];
    return NULL;
}

static bool of_layer(const Canvas *c, const End *e, u32 layer)
{
    if (e->kind == END_LAYER) return !layer || e->id == layer;
    int g = e->kind == END_GUIDE ? canvas_find_guide(c, e->id) : -1;
    return g >= 0 && c->guide.v[g].layer && (!layer || c->guide.v[g].layer == layer);
}

bool tie_touches(const Canvas *c, const Relation *r, u32 layer)
{
    bool any = of_layer(c, &r->a, layer) || of_layer(c, &r->b, layer);
    return layer ? any : !any;
}

int ties_of(const Canvas *c, u32 layer)
{
    int n = 0;
    for (int i = 0; i < c->relation.n; i++) n += tie_touches(c, &c->relation.v[i], layer);
    return n;
}

static bool has_number(const Relation *r) { return r->kind == REL_DISTANCE || r->kind == REL_ANGLE; }

static const char *kind_name(const Canvas *c, const Relation *r)
{
    static const char *const keys[REL_KINDS] = { "relation.distance", "relation.angle", "relation.parallel", "relation.perpendicular", "relation.tangent", "relation.coincident", "relation.equal" };
    return tr(strcmp(ties_icon(c, r), "concentric") ? keys[r->kind] : "relation.concentric");
}

/* Its name, that drags it, and its value, that takes units and formulas. id: more than one of them may be seen. */
static void value(const Project *p, const Relation *r, int id, Rect name, Rect field)
{
    char s[256], to[256];
    snprintf(s, sizeof s, "d%d", host_dimension(p, r->id));
    field_name(name, s);
    draw_text(name, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.accent, s);
    ties_written(p, r, s, sizeof s);
    u32 me = ui_id("tie value", (int)r->id * 4096 + id);
    if (rules_bind(p->rules, r->id, "value") < 0) {     /* a formula is not dragged */
        double v = r->value, step = r->kind == REL_ANGLE ? 1 : field_step(unit_decimals(p->unit)) * unit_px(p->unit, p->dpi);
        if (field_drag(me, field, &v, 0, r->kind == REL_ANGLE ? 180 : 1e6, step)) edit_do((Edit){ .kind = EDIT_RELATION_VALUE, .a = (int)r->id, .v = v });
    }
    str_copy(to, sizeof to, s);
    if (text_field(me, field, to, sizeof to, ALIGN_LEFT) && strcmp(s, to)) ties_write(p, r, to);
}

void tie_row(const Project *p, const Canvas *c, const Relation *r, u32 layer, Rect all, Rect t)
{
    char a[120], b[120], says[300];
    bool on = ties.chosen == r->id, bad = ties_blamed(r->id), number = has_number(r);
    int id = (int)layer;
    Rect field = { 0 };
    if (number) { field = cut_right(&t, dp(64)); cut_right(&t, dp(4)); }
    Act act = ui_act(ui_id("tie", (int)r->id * 4096 + id), (Rect){ all.x0, all.y0, number ? t.x1 : all.x1, all.y1 });
    if (on || act.hot) draw_rect(all, dp(3), on ? theme.press : theme.raised);
    draw_icon(cut_left(&t, dp(18)), ties_icon(c, r), 14, bad ? theme.danger : theme.accent);
    cut_left(&t, dp(6));
    if (number) value(p, r, id, cut_left(&t, dp(22)), rect_inset(field, dp(1)));
    bool first = layer && r->a.kind == END_LAYER && r->a.id == layer, second = layer && r->b.kind == END_LAYER && r->b.id == layer;
    ties_name(c, &r->a, a, sizeof a);
    ties_name(c, &r->b, b, sizeof b);
    if (first != second) snprintf(says, sizeof says, "%s", first ? b : a); else snprintf(says, sizeof says, "%s, %s", a, b);
    draw_text(t, ALIGN_LEFT, on ? FONT_STRONG : FONT_REGULAR, TEXT_SMALL, bad ? theme.danger : theme.text, says);
    if (act.hot) { char tip[420]; snprintf(tip, sizeof tip, "%s: %s, %s", kind_name(c, r), a, b); ui_tip(ui_id("tie", (int)r->id * 4096 + id), all, tip); }
    if (act.pressed || act.menu) { fx_pick(c, 0, -1); ties.n = 0; ties.chosen = r->id; assist.ties = true; ui_dirty_all(); }
    if (act.pressed && act.twice) ties_edit();
    if (act.menu) command_menu("relation", (Rect){ in.x, in.y, in.x, in.y });
}

float tie_props(Rect r, const Project *p, const Canvas *c, const Relation *t)
{
    char s[120];
    float top = r.y0;
    bool bad = ties_blamed(t->id);
    Rect head = cut_top(&r, dp(ROW_H));
    if (small_button(ui_id("tie delete", 0), cut_right(&head, dp(ROW_H)), "trash", tr("relation.delete"), true)) ties_remove();
    draw_icon(cut_left(&head, dp(20)), ties_icon(c, t), 14, bad ? theme.danger : theme.accent);
    draw_text(head, ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, bad ? theme.danger : theme.text, kind_name(c, t));
    cut_top(&r, dp(ROW_GAP));
    if (has_number(t)) {
        Rect row = cut_top(&r, dp(ROW_H));
        cut_top(&r, dp(ROW_GAP));
        value(p, t, 4095, cut_left(&row, dp(84)), row);
        if (t->along) {
            row = labelled(&r, tr("relation.along"), 84);
            draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, t->along == ALONG_X ? "X" : "Y");
        }
    }
    for (int i = 0; i < 2; i++) draw_text(labelled(&r, tr(i ? "relation.to" : "relation.from"), 84), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, ties_name(c, i ? &t->b : &t->a, s, sizeof s));
    if (t->kind == REL_ANGLE) dropdown(ui_id("tie unit", 0), labelled(&r, tr("relation.unit"), 84), angle_units, ANGLE_UNITS, NULL, &assist.angle_unit);
    return r.y0 - top;
}
