#include "tools/nib_editor.h"
#include "doc/peaks.h"
#include "doc/stamp.h"
#include "i18n/lang.h"
#include "platform/win.h"
#include "tools/nib_plane.h"
#include "ui/dialog.h"
#include "ui/relief.h"
#include "ui/values.h"

#define MOST_STEPS 200

enum { DRAW, RELIEF };                  /* its silhouette; and how much each place of it paints */

typedef VEC(Nib *) Nibs;

static int mode = DRAW;
static struct { Nibs undo, redo; } past[2];

/* ---- what has been done ---- */

static void empty(Nibs *v) { while (v->n) nib_free(v->v[--v->n]); }

static void change(int id, Nib *was)
{
    empty(&past[id].redo);
    if (past[id].undo.n == MOST_STEPS) { nib_free(past[id].undo.v[0]); vec_remove(&past[id].undo, 0); }
    vec_push(&past[id].undo, nib_ref(was));
    ui_dirty_all();
}

static void put(int id, Nib **nib, Nib *now)
{
    change(id, *nib);
    nib_free(*nib);
    *nib = now;
}

void nib_editor_put(int id, Nib **nib, Nib *now) { put(id, nib, now); }

static void again(int id, Nib **nib, bool redo)
{
    Nibs *from = redo ? &past[id].redo : &past[id].undo, *to = redo ? &past[id].undo : &past[id].redo;
    if (!from->n) return;
    vec_push(to, *nib);
    *nib = from->v[--from->n];
    ui_dirty_all();
}
/* ---- its relief ---- */

/* made: the matrix that the points were for, the last time they were looked at. */
static struct { Peaks p; Nib *made; int on; } model[2] = { { .on = -1 }, { .on = -1 } };
static struct { Nib *of; u32 tex, rev, epoch, back; int w; Relief look; } hills[2];
static Relief turned = RELIEF_USUAL;
static struct { u32 id; int point; float y, from; bool moving; } pull;

/* What paints nearly nothing is still told from what is not in the silhouette. */
static float lifted(float v) { return .06f + .94f * v; }

typedef struct { const Nib *n; Stamp all; const Form *form; } Hill;      /* all: the silhouette, as if it painted the same everywhere */
static Hill hill_of[2];

static const Hill *ground_of(int id, Nib *n)
{
    Hill *h = &hill_of[id];
    h->n = n;
    if (h->form == n->form && h->all.levels) return h;
    Nib *even = nib_copy(n);
    for (int i = 0; i < even->w * even->h; i++) if (even->at[i]) even->at[i] = 255;
    stamp_free(&h->all);
    stamp_make(&h->all, even, 200);     /* it holds the curves: nobody else can be in that place */
    h->form = n->form;
    nib_free(even);
    return h;
}

/* In reaches from the centre. */
static void hill(const void *of, float x, float y, float o[4])
{
    const Hill *at = of;
    const Nib *n = at->n;
    float paints = 1, h = 0;
    if (stamp_at(&at->all, x, -y) > .5f) h = nib_field(n, n->cx + x * n->reach, n->cy - y * n->reach, NULL, &paints) > 0 ? lifted(paints) : 1;
    for (int k = 0; k < 3; k++) o[k] = (float)(theme.text >> 8 * k & 255) / 255 * h;
    o[3] = h;
}

static void set_made(int id, Nib *n) { nib_ref(n); nib_free(model[id].made); model[id].made = n; }

/* Whatever was done to it somewhere else. */
static void follow(int id, Nib *n)
{
    if (model[id].made == n || (model[id].made && nib_same(model[id].made, n))) return;
    if (!peaks_move(&model[id].p, n)) { peaks_find(&model[id].p, n); model[id].on = -1; }
    set_made(id, n);
}

static void apply(int id, Nib **nib)
{
    Nib *now = peaks_nib(&model[id].p);
    nib_free(*nib);
    *nib = now;
    set_made(id, now);
    ui_dirty_all();
}

static void peak_at(int id, const Ground *g, int i, float *sx, float *sy, float *fx, float *fy)
{
    const Nib *n = model[id].p.base;
    const Peak *k = &model[id].p.at[i];
    float x = (k->x - n->cx) / n->reach, y = (n->cy - k->y) / n->reach;
    relief_put(&turned, g, x, y, lifted(peaks_value(&model[id].p, i)), sx, sy);
    relief_put(&turned, g, x, y, 0, fx, fy);
}

static int peak_under(int id, const Ground *g, float *off)
{
    float best = dp(9), x, y, fx, fy;
    int hit = -1;
    for (int i = 0; i < model[id].p.n; i++) {
        peak_at(id, g, i, &x, &y, &fx, &fy);
        float d = hypotf(in.x - x, in.y - y);
        if (d < best) { best = d; hit = i; *off = y - in.y; }
    }
    return hit;
}

static void land(Rect r, u32 me, int id, Nib **nib)
{
    float side = fmin2(rect_w(r), rect_h(r)), off = 0, x, y, fx, fy;
    Rect b = rect(floorf(r.x0 + (rect_w(r) - side) / 2), r.y0, floorf(side), floorf(side));
    Ground g = { floorf((b.x0 + b.x1) / 2), floorf((b.y0 + b.y1) / 2), rect_w(b) / 2 - dp(8) };
    Peaks *p = &model[id].p;
    bool turning = relief_turn(&turned, me, b);
    Act a = turning ? (Act){ 0 } : ui_act(me, b);
    if ((*nib)->reach <= 0) { draw_paragraph(rect_inset(b, dp(16)), TEXT_SMALL, theme.muted, tr("nib.relief.empty"), true); return; }
    const Hill *of = ground_of(id, *nib);
    int hot = a.hot && !a.held ? peak_under(id, &g, &off) : -1;
    if (a.pressed) {
        int hit = peak_under(id, &g, &off);
        if (hit < 0 && relief_pick(&turned, &g, hill, of, in.x, in.y, &x, &y)) { hit = peaks_add(p, (*nib)->cx + x * (*nib)->reach, (*nib)->cy - y * (*nib)->reach); off = 0; }
        model[id].on = hit;
        pull.id = hit < 0 ? 0 : me;
        pull.point = hit;
        pull.y = in.y;
        pull.moving = false;
        if (hit >= 0) pull.from = peaks_value(p, hit);
        ui_dirty_all();
    } else if (pull.id == me && a.held && pull.point < p->n) {
        float dy = in.y - pull.y;
        if (!pull.moving && fabsf(dy) >= dp(3)) { pull.moving = true; change(id, *nib); }
        if (pull.moving) {
            float now = fclamp(pull.from - dy / relief_rise(&turned, &g) * (in.shift ? .1f : 1), 0, 1);
            if (now != peaks_value(p, pull.point)) { peaks_set(p, pull.point, now); apply(id, nib); }
        }
    }
    if (!in.down[MOUSE_LEFT] && pull.id == me) pull.id = 0;
    if (a.menu) {
        int hit = peak_under(id, &g, &off);
        if (hit >= 0) {                 /* and what it did goes with it */
            bool did = p->at[hit].by != 0;
            if (did) { change(id, *nib); }
            peaks_drop(p, hit);
            model[id].on = -1;
            if (did) apply(id, nib);
            ui_dirty_all();
        }
    }
    of = ground_of(id, *nib);
    int w = (int)rect_w(b) * 2;
    if (hills[id].of != *nib || hills[id].w != w || hills[id].epoch != texture_epoch() || hills[id].back != theme.surface || !relief_same(&hills[id].look, &turned)) {
        u32 *px = mem_alloc((size_t)w * (size_t)w * sizeof *px);
        relief_paint(&turned, px, w, g.r * 2, hill, of);
        if (!hills[id].tex) hills[id].tex = texture_new();
        texture_set(hills[id].tex, w, w, 1, px);
        mem_free(px);
        nib_ref(*nib);
        nib_free(hills[id].of);
        hills[id].of = *nib;
        hills[id].rev++;
        hills[id].w = w;
        hills[id].epoch = texture_epoch();
        hills[id].back = theme.surface;
        hills[id].look = turned;
    }
    draw_image(b, (Rect){ 0, 0, 1, 1 }, hills[id].tex, hills[id].rev, false);
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < p->n; i++) {
        bool on = i == model[id].on;
        if (on != pass) continue;
        peak_at(id, &g, i, &x, &y, &fx, &fy);
        draw_line(x, y, fx, fy, dp(1), color_alpha(on ? theme.accent : 0xFFFFFFFF, .6f));
        relief_knob(x, y, dp(on || i == hot ? 6 : 5), color_mix(0xFF000000, 0xFFFFFFFF, peaks_value(p, i)), on, 1);
    }
    if (hot >= 0 || pull.id == me) ui_set_cursor(CURSOR_NS);
    else if (a.hot && relief_pick(&turned, &g, hill, of, in.x, in.y, &x, &y)) ui_set_cursor(CURSOR_CROSS);
}

static void opacity(Rect *r, int id, Nib **nib)
{
    Peaks *p = &model[id].p;
    int on = model[id].on;
    if (on < 0 || on >= p->n) { cut_top(r, draw_paragraph(*r, TEXT_SMALL, theme.muted, tr("nib.relief.hint"), true) + dp(ROW_GAP)); return; }
    static u32 during;
    double v = peaks_value(p, on) * 100;
    if (value_field(ui_id("opacity", id), rect(r->x0, r->y0, fmin2(rect_w(*r), dp(118)), dp(ROW_H)), tr("halo.opacity"), &v, 0, 100, false, " %")) {
        if (during != ui_gesture()) { during = ui_gesture(); change(id, *nib); }
        peaks_set(p, on, (float)v / 100);
        apply(id, nib);
    }
    cut_top(r, dp(ROW_GAP));
}
/* ---- all of it ---- */

static bool tool(Rect *row, const char *icon, const char *tip, bool on)
{
    float s = dp(ROW_H);
    bool hit = icon_button(ui_id(tip, 0), rect(row->x0, row->y0, s, s), icon, tr(tip), on);
    row->x0 += s + dp(1);
    return hit;
}

static bool action(Rect *row, const char *icon, const char *tip, bool enabled)
{
    bool hit = small_button(ui_id(tip, 0), cut_right(row, dp(ROW_H)), icon, tr(tip), enabled);
    cut_right(row, dp(1));
    return hit;
}

static void even_out(int id, Nib **nib)
{
    change(id, *nib);
    Nib *n = nib_own(nib);
    for (int i = 0; i < n->w * n->h; i++) if (n->at[i]) n->at[i] = 255;
}

/* What draws, and by itself whether it adds or takes out: nothing depends on what there was under it. */
static void drawing(Rect *row, int id, Nib **nib, float how_wide)
{
    static const struct { const char *icon, *tip; } tools[PLANE_TOOLS] = {
        { "nodes", "nib.nodes" }, { "lasso", "nib.free" }, { "nib-lines", "nib.lines" }, { "nib-box", "nib.box" }, { "nib-oval", "nib.oval" },
    };
    const char *ways[] = { tr("nib.add"), tr("nib.take") };
    int takes = plane_look.takes;
    for (int i = 0; i < PLANE_TOOLS; i++) if (tool(row, tools[i].icon, tools[i].tip, plane_look.tool == (PlaneTool)i)) plane_look.tool = (PlaneTool)i;
    cut_left(row, dp(6));
    if (segments(ui_id("takes", id), cut_left(row, how_wide > 0 ? dp(how_wide) : rect_w(*row)), ways, 2, &takes, 0)) {
        plane_look.takes = takes == 1;
        if (plane_look.tool == PLANE_NODES) nib_plane_takes(id, nib, takes == 1, change);       /* those that are chosen */
    }
}

static void mirrors(Rect *row)
{
    if (tool(row, "flip-h", "nib.sides", plane_look.mirror & NIB_SIDES)) plane_look.mirror ^= NIB_SIDES;
    if (tool(row, "flip-v", "nib.ends", plane_look.mirror & NIB_ENDS)) plane_look.mirror ^= NIB_ENDS;
}

static void steps(Rect *row, int id, Nib **nib)
{
    if (action(row, "redo", "edit.redo", past[id].redo.n > 0)) again(id, nib, true);
    if (action(row, "undo", "edit.undo", past[id].undo.n > 0)) again(id, nib, false);
}

static void actions(Rect *row, int id, Nib **nib)
{
    if (mode == RELIEF) {
        if (action(row, "nib-full", "nib.even", (*nib)->reach > 0)) even_out(id, nib);
        if (action(row, "nib-invert", "nib.invert", true)) { change(id, *nib); nib_invert(nib_own(nib)); }
        return;
    }
    bool some = nib_plane_some(id);
    if (action(row, some ? "trash" : "clear", some ? "nib.delete" : "nib.clear", (*nib)->form->loops > 0)) { if (some) nib_plane_drop(id, nib, change); else put(id, nib, nib_curved(form_new(NULL), NULL)); }
    if (action(row, "rotate-right", "nib.turn", true)) put(id, nib, nib_turn(*nib));
}
static void shapes(Rect row, int id, Nib **nib)
{
    const char *names[NIB_SHAPES + 1];
    char key[24];
    for (int i = 0; i < NIB_SHAPES; i++) { snprintf(key, sizeof key, "tip.%s", nib_shape_id(i)); names[i] = tr(key); }
    names[NIB_SHAPES] = tr("nib.shapes");
    int now = NIB_SHAPES;               /* it is not a state: it only draws one */
    if (dropdown(ui_id("shape", id), row, names, NIB_SHAPES, NULL, &now)) put(id, nib, nib_ready(now));
    if (now == NIB_SHAPES) { row.x0 += dp(7); row.x1 -= dp(20); draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, names[NIB_SHAPES]); }
}

static const char *hint(void) { return tr(plane_look.tool == PLANE_NODES ? "nib.hint.nodes" : plane_look.tool == PLANE_LINES ? "nib.hint.lines" : "nib.hint.draw"); }

static void plane(Rect area, int id, Nib **nib)
{
    u32 me = ui_id("plane", id);
    if (mode == RELIEF) { follow(id, *nib); land(area, ui_id("land", id), id, nib); return; }
    if (ui_focus() == me && in.ctrl && !ui_typing()) {
        if (ui_key_hit('Z')) again(id, nib, in.shift);
        if (ui_key_hit('Y')) again(id, nib, true);
    }
    nib_plane(area, me, id, nib, change);
}

/* All of it in one bar, with as much room as there is for the plane. */
static void nib_large(Rect r, int id, Nib **nib)
{
    const char *modes[] = { tr("nib.draw"), tr("nib.relief") };
    Rect row = cut_top(&r, dp(ROW_H));
    cut_top(&r, dp(8));
    if (segments(ui_id("mode", id), cut_left(&row, dp(150)), modes, 2, &mode, 0)) ui_dirty_all();
    cut_left(&row, dp(16));
    steps(&row, id, nib);
    cut_right(&row, dp(8));
    actions(&row, id, nib);
    cut_right(&row, dp(16));
    if (mode == DRAW) { drawing(&row, id, nib, 130); cut_left(&row, dp(16)); mirrors(&row); cut_left(&row, dp(16)); }
    shapes(cut_left(&row, fmin2(rect_w(row), dp(130))), id, nib);
    Rect foot = cut_bottom(&r, dp(mode == RELIEF ? 34 : 18));
    cut_bottom(&r, dp(8));
    plane(r, id, nib);
    if (mode == RELIEF) opacity(&foot, id, nib);
    else draw_paragraph(foot, TEXT_SMALL, theme.muted, hint(), true);
}

void nib_editor(Rect *r, int id, Nib **nib)
{
    const char *modes[] = { tr("nib.draw"), tr("nib.relief") };
    if (!(*nib)->form) { Nib *n = nib_traced(*nib); nib_free(*nib); *nib = n; }
    Rect row = cut_top(r, dp(ROW_H));
    if (action(&row, "expand", "nib.large", true)) nib_editor_open(id, nib);
    cut_right(&row, dp(3));
    if (segments(ui_id("mode", id), row, modes, 2, &mode, 0)) ui_dirty_all();
    cut_top(r, dp(ROW_GAP));
    if (mode == DRAW) { row = cut_top(r, dp(ROW_H)); drawing(&row, id, nib, 0); cut_top(r, dp(ROW_GAP)); }
    plane(cut_top(r, floorf(rect_w(*r))), id, nib);
    cut_top(r, dp(ROW_GAP));
    row = cut_top(r, dp(ROW_H));
    steps(&row, id, nib);
    actions(&row, id, nib);
    cut_right(&row, dp(2));
    if (mode == DRAW) { mirrors(&row); cut_left(&row, dp(2)); }
    shapes(row, id, nib);
    cut_top(r, dp(ROW_GAP));
    if (mode == RELIEF) opacity(r, id, nib);
}
static struct { int id; Nib **nib, *was; } large;

static void view(Rect c, void *user)
{
    (void)user;
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    cut_bottom(&c, dp(10));
    if (!ui_typing() && in.ctrl) {
        if (ui_key_hit('Z')) again(large.id, large.nib, in.shift);
        if (ui_key_hit('Y')) again(large.id, large.nib, true);
    }
    nib_large(c, large.id, large.nib);
    Answer a = dialog_foot(foot, tr("nib.done"), true, NULL);
    if (a == DIALOG_STAY) return;
    if (a == DIALOG_NO && !nib_same(large.was, *large.nib)) put(large.id, large.nib, nib_ref(large.was));     /* this too can be undone */
    nib_free(large.was);
    large.was = NULL;
    dialog_close();
}

/* As large as the window lets it be. */
void nib_editor_open(int id, Nib **nib)
{
    large.id = id;
    large.nib = nib;
    nib_free(large.was);
    large.was = nib_ref(*nib);
    dialog_open("nib.title", 1500, 1300, view, NULL);
}
