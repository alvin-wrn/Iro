#include "panels/guide_props.h"
#include "canvas/guides.h"
#include "canvas/length.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "tools/color.h"
#include "ui/widgets.h"

#define MOST 1e6
#define NAME 84.f

static void put(int i, Guide g, bool held)      /* held: it has its own hold of its curve */
{
    if (!held) guide_hold(&g);
    edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = i, .guide = g });
}

static bool length(Rect *c, const char *key, int n, const Project *p, double *v, double whole, double lo)
{
    return length_field(ui_id(key, n), labelled(c, tr(key), NAME), p, v, whole, lo, MOST);
}

static bool degrees(Rect *c, const char *key, double *v, double lo, double hi) { return number_field(ui_id(key, 0), labelled(c, tr(key), NAME), v, lo, hi, 2, "\xC2\xB0"); }

static void color(Rect *c, const Guide *g, int i)
{
    static const u32 v[] = { 0, 0xFFE5534B, 0xFFE8C547, 0xFF6CC26C, 0xFF9B7BE0, 0xFFFFFFFF };
    Rect r = labelled(c, tr("panel.color"), NAME);
    float step = fmin2(dp(24), floorf(rect_w(r) / (COUNT(v) + 1)));
    for (int k = 0; k <= COUNT(v); k++) {
        bool own = k == COUNT(v);               /* the last one is that of the brush */
        u32 now = own ? color_rgb() : v[k];
        Rect b = cut_left(&r, step), dot = rect(b.x0 + dp(3), floorf((b.y0 + b.y1) / 2) - dp(7), dp(14), dp(14));
        if (own ? g->color == now : g->color == v[k]) draw_rect(rect_inset(dot, -dp(2)), dp(own ? 3 : 9), theme.accent);
        draw_rect(dot, dp(own ? 2 : 7), now ? now : GUIDE_COLOR);
        if (own) ui_tip(ui_id("color", k), b, tr("guide.color.own"));
        if (ui_act(ui_id("color", k), b).clicked) { Guide n = *g; n.color = now; put(i, n, false); }
    }
}

/* Another way of going through them, that looks as much as it can like the one before. */
static void change_kind(int i, const Guide *old, int kind, bool closed)
{
    const Curve *v = old->curve;
    Guide g = *old;
    int n = 0;
    double (*pt)[2] = mem_alloc((size_t)(v->n + v->pieces * 3 + 4) * sizeof *pt);
    if (kind == CURVE_BEZIER && v->kind != CURVE_BEZIER) {
        for (int k = 0; k < v->pieces; k++) { memcpy(pt + n, v->cubic[k], 3 * sizeof *pt); n += 3; }
        if (!v->closed) memcpy(pt[n++], v->cubic[v->pieces - 1][3], sizeof *pt);
    } else for (int k = 0; k < v->n; k++) if (kind == CURVE_BEZIER || v->kind != CURVE_BEZIER || k % 3 == 0) memcpy(pt[n++], v->pt[k], sizeof *pt);
    if (kind == CURVE_BEZIER && closed && n % 3 == 1) {         /* two more to come back to the first one */
        for (int k = 0; k < 2; k++) { pt[n][k] = 2 * pt[n - 1][k] - pt[n - 2][k]; pt[n + 1][k] = 2 * pt[0][k] - pt[1][k]; }
        n += 2;
    }
    if (kind == CURVE_BEZIER && !closed && n % 3 == 0) n -= 2;
    g.curve = curve_new((CurveKind)kind, closed, pt, n);
    mem_free(pt);
    if (g.curve) put(i, g, true);
}

static void curve(Rect *c, const Project *p, const Canvas *cv, const Guide *old, int i)
{
    static const char *const keys[CURVE_KINDS] = { "guide.curve.through", "guide.curve.smooth", "guide.curve.bezier" };
    const char *names[CURVE_KINDS];
    const Curve *v = old->curve;
    int kind = (int)v->kind, at = guides_point(old->id);
    bool closed = v->closed;
    for (int k = 0; k < CURVE_KINDS; k++) names[k] = tr(keys[k]);
    if (dropdown(ui_id("curve", 0), labelled(c, tr("guide.curve"), NAME), names, CURVE_KINDS, NULL, &kind)) change_kind(i, old, kind, closed);
    if (toggle(ui_id("closed", 0), cut_top(c, dp(20)), tr("guide.curve.closed"), &closed)) change_kind(i, old, kind, closed);
    char s[96];
    if (at < 0 || at >= v->n) {
        snprintf(s, sizeof s, tr("guide.points"), v->n);
        draw_text(cut_top(c, dp(20)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
        return;
    }
    snprintf(s, sizeof s, tr("guide.point"), at + 1, v->n);
    Rect row = cut_top(c, dp(ROW_H));
    bool drop = small_button(ui_id("drop", 0), cut_right(&row, dp(ROW_H)), "trash", tr("guide.point.delete"), v->kind != CURVE_BEZIER || at % 3 == 0);
    draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
    cut_top(c, dp(ROW_GAP));
    double x = v->pt[at][0], y = v->pt[at][1];
    bool moved = length(c, "guide.x", 1, p, &x, cv->w, -MOST);
    moved |= length(c, "guide.y", 1, p, &y, cv->h, -MOST);
    if (!moved && !drop) return;
    Guide g = *old;
    guide_hold(&g);
    if (moved) guide_drag_point(&g, at, x, y, false);
    if (!drop || guide_drop_point(&g, at)) put(i, g, true); else guide_leave(&g);
}

static void shape(Rect *c, const Project *p, const Canvas *cv, const Guide *old, int i)
{
    Guide g = *old;
    double at;
    char axis = guide_axis(&g, &at);
    bool changed = false;
    if (g.shape == GUIDE_CURVE) { curve(c, p, cv, old, i); return; }
    /* a line straight up is only somewhere sideways */
    if (axis != 'y') changed |= length(c, "guide.x", 0, p, &g.x, cv->w, -MOST);
    if (axis != 'x') changed |= length(c, "guide.y", 0, p, &g.y, cv->h, -MOST);
    if (g.shape == GUIDE_LINE) {
        changed |= degrees(c, "guide.angle", &g.angle, -360, 360);
        if (g.length) {
            /* one that is tied changes through what says how long it is */
            const Relation *is = relation_length(cv, g.id);
            double v = is ? is->value : g.length;
            bool fixed = is != NULL, endless = false;
            if (length(c, "guide.length", 0, p, &v, cv->w, 1)) {
                if (is) edit_do((Edit){ .kind = EDIT_RELATION_VALUE, .a = (int)is->id, .v = v }); else { g.length = v; changed = true; }
            }
            if (toggle(ui_id("fixed", 0), cut_top(c, dp(20)), tr("guide.fixed"), &fixed)) {
                if (is) edit_do((Edit){ .kind = EDIT_RELATION_DELETE, .a = (int)is->id });
                else edit_do((Edit){ .kind = EDIT_RELATION_ADD, .relation = { .kind = REL_DISTANCE, .value = NAN, .a = { .kind = END_GUIDE, .id = g.id, .part = KEY_START }, .b = { .kind = END_GUIDE, .id = g.id, .part = KEY_END } } });
            }
            if (toggle(ui_id("endless", 0), cut_top(c, dp(20)), tr("guide.endless"), &endless)) { g.length = 0; changed = true; }
        } else {
            bool endless = true;
            if (toggle(ui_id("endless", 0), cut_top(c, dp(20)), tr("guide.endless"), &endless)) {
                /* half of the canvas, around its point */
                double x, y;
                g.length = fmax(1, fmin(cv->w, cv->h) / 2.);
                guide_point(&g, p->aspect, -g.length / 2, &x, &y);
                g.x = x;
                g.y = y;
                changed = true;
            }
        }
        cut_top(c, dp(ROW_GAP));
    } else {
        changed |= length(c, "guide.radius", 0, p, &g.radius, cv->w, 1);
        changed |= degrees(c, "guide.from", &g.angle, -360, 360);
        changed |= degrees(c, "guide.sweep", &g.sweep, 1, 360);
    }
    if (changed) put(i, g, false);
}

float guide_props(Rect r, const Project *p, const Canvas *c, int i)
{
    const Guide *g = &c->guide.v[i];
    static const char *const icons[GUIDE_SHAPES] = { "guide-angle", "guide-arc", "guide-curve" };
    float top = r.y0;
    Rect head = cut_top(&r, dp(ROW_H));
    if (small_button(ui_id("delete", 0), cut_right(&head, dp(ROW_H)), "trash", tr("guides.delete"), true)) edit_do((Edit){ .kind = EDIT_NODE_DELETE, .node = g->id });
    if (icon_button(ui_id("lock", 0), cut_right(&head, dp(ROW_H)), g->locked ? "lock" : "unlock", tr("layer.lock"), g->locked)) edit_do((Edit){ .kind = EDIT_NODE_LOCKED, .node = g->id, .a = !g->locked });
    if (icon_button(ui_id("eye", 0), cut_right(&head, dp(ROW_H)), g->hidden ? "eye-off" : "eye", tr("layer.show"), false)) edit_do((Edit){ .kind = EDIT_NODE_HIDDEN, .node = g->id, .a = !g->hidden });
    draw_icon(cut_left(&head, dp(20)), icons[g->shape], 14, guides_color(g));
    draw_text(head, ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, theme.text, tr(guides_kind(g)));
    cut_top(&r, dp(ROW_GAP));
    char name[sizeof g->name];
    str_copy(name, sizeof name, g->name);
    if (text_field(ui_id("name", (int)g->id), labelled(&r, tr("guide.name"), NAME), name, sizeof name, ALIGN_LEFT) && strcmp(name, g->name)) {
        Edit e = { .kind = EDIT_NODE_NAME, .node = g->id };
        str_copy(e.text, sizeof e.text, name);
        edit_do(e);
    }
    color(&r, g, i);
    shape(&r, p, c, g, i);
    length_switch(ui_id("unit", 0), labelled(&r, tr("guide.unit"), NAME), p);
    /* it is tied to a layer by dropping it on it, in the list */
    int with = g->layer ? canvas_find_layer(c, g->layer) : -1;
    if (with < 0) cut_top(&r, draw_paragraph(r, TEXT_SMALL, theme.muted, tr("guide.layer.hint"), true));
    else {
        Rect row = labelled(&r, tr("guide.layer.now"), NAME);
        if (small_button(ui_id("layer", 0), cut_right(&row, dp(ROW_H)), "clear", tr("guide.layer.leave"), true)) edit_do((Edit){ .kind = EDIT_GUIDE_LAYER, .a = i });
        draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, c->layer.v[with].name);
    }
    return r.y0 - top;
}
