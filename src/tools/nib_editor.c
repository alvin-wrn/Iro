#include "tools/nib_editor.h"
#include "doc/peaks.h"
#include "i18n/lang.h"
#include "platform/win.h"
#include "ui/dialog.h"
#include "ui/relief.h"
#include "ui/widgets.h"

#define MOST_STEPS 200
#define PEN (-1)                        /* the others are a NibFigure */

enum { DRAW, RELIEF };                  /* its silhouette; and how much each place of it paints */

typedef VEC(Nib *) Nibs;

static struct { int tool, mirror, mode; bool full; } look = { PEN, 0, DRAW, true };
static struct { Nibs undo, redo; Nib *whole; } past[2];         /* whole: as it was drawn, before it was given more or fewer points */
static struct { u32 id; Nib *before; int x0, y0, x, y; bool paint; } drag;
static struct { Nib *of; u32 tex, rev, epoch, back; } seen[2];

/* ---- what has been done ---- */

static void empty(Nibs *v) { while (v->n) nib_free(v->v[--v->n]); }

static void change(int id, const Nib *was)
{
    empty(&past[id].redo);
    if (past[id].undo.n == MOST_STEPS) { nib_free(past[id].undo.v[0]); vec_remove(&past[id].undo, 0); }
    vec_push(&past[id].undo, nib_ref((Nib *)was));
    ui_dirty_all();
}

static void put(int id, Nib **nib, Nib *now)
{
    change(id, *nib);
    nib_free(*nib);
    *nib = now;
}

static void drawn(int id) { nib_free(past[id].whole); past[id].whole = NULL; }

void nib_editor_put(int id, Nib **nib, Nib *now) { put(id, nib, now); drawn(id); }

static void again(int id, Nib **nib, bool redo)
{
    Nibs *from = redo ? &past[id].redo : &past[id].undo, *to = redo ? &past[id].undo : &past[id].redo;
    if (!from->n) return;
    vec_push(to, *nib);
    *nib = from->v[--from->n];
    drawn(id);
    ui_dirty_all();
}

/* ---- the matrix ---- */

static void picture(int id, Nib *n)
{
    if (seen[id].of == n && seen[id].epoch == texture_epoch() && seen[id].back == theme.raised) return;
    u32 *px = mem_alloc((size_t)n->w * (size_t)n->h * sizeof *px);
    for (int y = 0; y < n->h; y++) for (int x = 0; x < n->w; x++)
        px[y * n->w + x] = color_mix((x + y) & 1 ? theme.raised : color_mix(theme.raised, theme.surface, .45f), theme.text, n->at[y * n->w + x] ? .3f + .7f * (float)n->at[y * n->w + x] / 255 : 0);
    if (!seen[id].tex) seen[id].tex = texture_new();
    texture_set(seen[id].tex, n->w, n->h, 1, px);
    mem_free(px);
    nib_ref(n);                         /* so that whoever writes on it makes another one */
    nib_free(seen[id].of);
    seen[id].of = n;
    seen[id].rev++;
    seen[id].epoch = texture_epoch();
    seen[id].back = theme.raised;
}

static void figure(Nib **nib)
{
    int x0 = drag.x0, y0 = drag.y0, dx = drag.x - x0, dy = drag.y - y0;
    if (in.shift && look.tool != NIB_LINE) {        /* as wide as high */
        int k = imax(abs(dx), abs(dy));
        dx = dx < 0 ? -k : k;
        dy = dy < 0 ? -k : k;
    } else if (in.shift) {              /* straight, or half way */
        if (abs(dx) > 2 * abs(dy)) dy = 0;
        else if (abs(dy) > 2 * abs(dx)) dx = 0;
        else dy = dy < 0 ? -abs(dx) : abs(dx);
    }
    int x1 = x0 + dx, y1 = y0 + dy;
    if (in.alt) { x0 -= dx; y0 -= dy; }             /* from its middle */
    nib_free(*nib);
    *nib = nib_ref(drag.before);
    nib_sketch(nib_own(nib), (NibFigure)look.tool, x0, y0, x1, y1, drag.paint, look.full, look.mirror);
}

static void matrix(Rect r, u32 me, int id, Nib **nib)
{
    float cell = fmin2(rect_w(r) / (float)(*nib)->w, rect_h(r) / (float)(*nib)->h), w = cell * (float)(*nib)->w, h = cell * (float)(*nib)->h;
    Rect b = rect(floorf(r.x0 + (rect_w(r) - w) / 2), r.y0, w, h);
    Act a = ui_act(me, b);
    int x = (int)floorf((in.x - b.x0) / cell), y = (int)floorf((in.y - b.y0) / cell);
    bool right = a.hot && in.pressed[MOUSE_RIGHT] && !ui_active();
    if (right) ui_grab(me);
    if ((a.pressed || right) && x >= 0 && y >= 0 && x < (*nib)->w && y < (*nib)->h) {
        bool paint = !right && !(look.tool == PEN && (*nib)->at[y * (*nib)->w + x]);       /* what is already there is taken out */
        change(id, *nib);
        drawn(id);
        nib_free(drag.before);
        drag.id = me;
        drag.before = nib_ref(*nib);
        drag.x0 = drag.x = x;
        drag.y0 = drag.y = y;
        drag.paint = paint;
        if (look.tool == PEN || look.tool == NIB_FILL) nib_sketch(nib_own(nib), look.tool == PEN ? NIB_LINE : NIB_FILL, x, y, x, y, paint, true, look.mirror);
        else figure(nib);
    } else if (drag.id == me && ui_active() == me) {
        bool moved = x != drag.x || y != drag.y;
        int fx = drag.x, fy = drag.y;
        drag.x = x;
        drag.y = y;
        if (look.tool == PEN && moved) nib_sketch(nib_own(nib), NIB_LINE, fx, fy, x, y, drag.paint, true, look.mirror);
        else if (look.tool != PEN && look.tool != NIB_FILL) figure(nib);
        if (moved) ui_dirty_all();
    }
    if (drag.id == me && !in.down[MOUSE_LEFT] && !in.down[MOUSE_RIGHT]) { drag.id = 0; nib_free(drag.before); drag.before = NULL; ui_dirty_all(); }
    Nib *n = *nib;
    picture(id, n);
    draw_image(b, (Rect){ 0, 0, 1, 1 }, seen[id].tex, seen[id].rev, true);
    clip_push(b);
    if (n->reach > 0) {                 /* where its centre is, and how far it goes: that is its size */
        float cx = b.x0 + n->cx * cell, cy = b.y0 + n->cy * cell, k = dp(4);
        draw_arc(cx, cy, n->reach * cell, dp(1), 0, 7, color_alpha(theme.accent, .7f));
        draw_line(cx - k, cy, cx + k, cy, dp(1.5f), theme.accent);
        draw_line(cx, cy - k, cx, cy + k, dp(1.5f), theme.accent);
    }
    if (a.hot && drag.id != me) {
        for (int k = 0; k < 4; k++) {
            if (k & ~look.mirror) continue;
            float px = (float)(k & NIB_SIDES ? n->w - 1 - x : x), py = (float)(k & NIB_ENDS ? n->h - 1 - y : y);
            draw_rect(rect(b.x0 + px * cell, b.y0 + py * cell, cell, cell), 0, color_alpha(theme.accent, k ? .35f : .6f));
        }
        ui_tip(me, b, tr("nib.hint"));
    }
    clip_pop();
    if (a.hot || drag.id == me) ui_set_cursor(CURSOR_CROSS);
}

/* ---- its relief ---- */

/* made: the matrix that the points were for, the last time they were looked at. */
static struct { Peaks p; Nib *made; int on; } model[2] = { { .on = -1 }, { .on = -1 } };
static struct { Nib *of; u32 tex, rev, epoch, back; int w; Relief look; } hills[2];
static Relief turned = RELIEF_USUAL;
static struct { u32 id; int point; float y, from; bool moving; } pull;

/* What paints nearly nothing is still told from what is not in the silhouette. */
static float lifted(float v) { return .06f + .94f * v; }

/* In reaches from the centre. */
static void hill(const void *of, float x, float y, float o[4])
{
    const Nib *n = of;
    float paints = 0, inside = nib_field(n, n->cx + x * n->reach, n->cy - y * n->reach, NULL, &paints), h = inside > NIB_EDGE ? lifted(paints) : 0;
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
    int hot = a.hot && !a.held ? peak_under(id, &g, &off) : -1;
    if (a.pressed) {
        int hit = peak_under(id, &g, &off);
        if (hit < 0 && relief_pick(&turned, &g, hill, *nib, in.x, in.y, &x, &y)) { hit = peaks_add(p, (*nib)->cx + x * (*nib)->reach, (*nib)->cy - y * (*nib)->reach); off = 0; }
        model[id].on = hit;
        pull.id = hit < 0 ? 0 : me;
        pull.point = hit;
        pull.y = in.y;
        pull.moving = false;
        if (hit >= 0) pull.from = peaks_value(p, hit);
        ui_dirty_all();
    } else if (pull.id == me && a.held && pull.point < p->n) {
        float dy = in.y - pull.y;
        if (!pull.moving && fabsf(dy) >= dp(3)) { pull.moving = true; change(id, *nib); drawn(id); }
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
            if (did) { change(id, *nib); drawn(id); }
            peaks_drop(p, hit);
            model[id].on = -1;
            if (did) apply(id, nib);
            ui_dirty_all();
        }
    }
    int w = (int)rect_w(b) * 2;
    if (hills[id].of != *nib || hills[id].w != w || hills[id].epoch != texture_epoch() || hills[id].back != theme.surface || !relief_same(&hills[id].look, &turned)) {
        u32 *px = mem_alloc((size_t)w * (size_t)w * sizeof *px);
        relief_paint(&turned, px, w, g.r * 2, hill, *nib);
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
    else if (a.hot && relief_pick(&turned, &g, hill, *nib, in.x, in.y, &x, &y)) ui_set_cursor(CURSOR_CROSS);
}

static void opacity(Rect *r, int id, Nib **nib)
{
    Peaks *p = &model[id].p;
    int on = model[id].on;
    if (on < 0 || on >= p->n) { cut_top(r, draw_paragraph(*r, TEXT_SMALL, theme.muted, tr("nib.relief.hint"), true) + dp(ROW_GAP)); return; }
    static u32 during;
    double v = peaks_value(p, on) * 100;
    if (slider(ui_id("opacity", id), cut_top(r, dp(ROW_H)), tr("halo.opacity"), &v, 0, 100, 1, " %")) {
        if (during != ui_gesture()) { during = ui_gesture(); change(id, *nib); drawn(id); }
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
    row->x0 += s + dp(2);
    return hit;
}

static bool action(Rect *row, const char *icon, const char *tip, bool enabled)
{
    bool hit = small_button(ui_id(tip, 0), cut_right(row, dp(ROW_H)), icon, tr(tip), enabled);
    cut_right(row, dp(2));
    return hit;
}

static void tools_row(Rect *r)
{
    static const struct { int tool; const char *icon, *tip; } tools[] = {
        { PEN, "edit", "nib.pen" }, { NIB_LINE, "nib-line", "nib.line" }, { NIB_BOX, "nib-box", "nib.box" }, { NIB_OVAL, "nib-oval", "nib.oval" }, { NIB_FILL, "nib-fill", "nib.fill" },
    };
    Rect row = cut_top(r, dp(ROW_H));
    for (int i = 0; i < COUNT(tools); i++) if (tool(&row, tools[i].icon, tools[i].tip, look.tool == tools[i].tool)) look.tool = tools[i].tool;
    row.x0 += dp(6);
    if (tool(&row, "nib-full", "nib.full", look.full)) look.full = !look.full;
    if (tool(&row, "flip-h", "nib.sides", look.mirror & NIB_SIDES)) look.mirror ^= NIB_SIDES;
    if (tool(&row, "flip-v", "nib.ends", look.mirror & NIB_ENDS)) look.mirror ^= NIB_ENDS;
    cut_top(r, dp(ROW_GAP));
}

static void even_out(int id, Nib **nib)
{
    change(id, *nib);
    drawn(id);
    Nib *n = nib_own(nib);
    for (int i = 0; i < n->w * n->h; i++) if (n->at[i]) n->at[i] = 255;
}

void nib_editor(Rect *r, int id, Nib **nib, float high)
{
    const char *modes[] = { tr("nib.draw"), tr("nib.relief") };
    if (segments(ui_id("mode", id), cut_top(r, dp(ROW_H)), modes, 2, &look.mode, 0)) ui_dirty_all();
    cut_top(r, dp(ROW_GAP));
    bool relief = look.mode == RELIEF;
    if (relief) follow(id, *nib);

    if (!relief) tools_row(r);

    Rect row = cut_top(r, dp(ROW_H));
    if (!high && action(&row, "maximize", "nib.large", true)) nib_editor_open(id, nib);
    if (action(&row, "redo", "edit.redo", past[id].redo.n > 0)) again(id, nib, true);
    if (action(&row, "undo", "edit.undo", past[id].undo.n > 0)) again(id, nib, false);
    if (relief) {
        if (action(&row, "nib-full", "nib.even", (*nib)->reach > 0)) even_out(id, nib);
    } else if (action(&row, "clear", "nib.clear", (*nib)->reach > 0)) { put(id, nib, nib_new((*nib)->w, (*nib)->h)); drawn(id); }
    if (action(&row, "nib-invert", "nib.invert", true)) { change(id, *nib); nib_invert(nib_own(nib)); drawn(id); }
    if (action(&row, "rotate-right", "nib.turn", true)) { put(id, nib, nib_turn(*nib)); drawn(id); }
    cut_right(&row, dp(2));
    const char *names[NIB_SHAPES + 1];
    char key[24];
    for (int i = 0; i < NIB_SHAPES; i++) { snprintf(key, sizeof key, "tip.%s", nib_shape_id(i)); names[i] = tr(key); }
    names[NIB_SHAPES] = tr("nib.shapes");
    int now = NIB_SHAPES;               /* it is not a state: it only draws one */
    if (dropdown(ui_id("shape", id), row, names, NIB_SHAPES, NULL, &now)) { put(id, nib, nib_shape(now, (*nib)->w, (*nib)->h)); drawn(id); }
    if (now == NIB_SHAPES) { row.x0 += dp(7); row.x1 -= dp(20); draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, names[NIB_SHAPES]); }
    cut_top(r, dp(ROW_GAP));

    float w = rect_w(*r), most = high > 0 ? high : w;
    Rect area = cut_top(r, floorf(high > 0 ? high : relief ? w : fmin2(most, w * (float)(*nib)->h / (float)(*nib)->w)));
    if (relief) { follow(id, *nib); land(area, ui_id("land", id), id, nib); } else matrix(area, ui_id("matrix", id), id, nib);
    cut_top(r, dp(ROW_GAP));

    if (relief) { opacity(r, id, nib); return; }
    row = labelled(r, tr("nib.points"), 76);
    double cols = (*nib)->w, rows = (*nib)->h;
    Rect left = cut_left(&row, floorf((rect_w(row) - dp(16)) / 2));
    bool hit = number_field(ui_id("columns", id), left, &cols, 1, NIB_MOST, 0, "");
    draw_text(cut_left(&row, dp(16)), ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, "\xC3\x97");
    hit |= number_field(ui_id("rows", id), row, &rows, 1, NIB_MOST, 0, "");
    if (hit) {
        if (!past[id].whole) past[id].whole = nib_ref(*nib);
        put(id, nib, nib_resize(past[id].whole, (int)(cols + .5), (int)(rows + .5)));
    }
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
    nib_editor(&c, large.id, large.nib, rect_h(c) - 5 * dp(ROW_H + ROW_GAP));
    Answer a = dialog_foot(foot, tr("nib.done"), true, NULL);
    if (a == DIALOG_STAY) return;
    if (a == DIALOG_NO && !nib_same(large.was, *large.nib)) { put(large.id, large.nib, nib_ref(large.was)); drawn(large.id); }     /* this too can be undone */
    nib_free(large.was);
    large.was = NULL;
    dialog_close();
}

void nib_editor_open(int id, Nib **nib)
{
    large.id = id;
    large.nib = nib;
    nib_free(large.was);
    large.was = nib_ref(*nib);
    dialog_open("nib.title", 620, 760, view, NULL);
}
