/* Guides by number, and how the magnet works. */
#include "app/commands.h"
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "ui/widgets.h"

static Scroll scroll;

static void title(Rect *c, const char *key)
{
    draw_text(cut_top(c, dp(18)), ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, theme.text, tr(key));
    cut_top(c, dp(2));
}

static void flag(Rect *c, const char *key, bool *v) { toggle(ui_id(key, 0), cut_top(c, dp(20)), tr(key), v); }

static void put(int i, Guide g) { edit_do((Edit){ .kind = EDIT_GUIDE_PUT, .a = i, .guide = g }); }

/* Two numbers side by side after a name. */
static bool pair(Rect *c, const char *name, const char *id, int i, double *a, double *b, double lo, double hi, int decimals, const char *unit)
{
    Rect row = cut_top(c, dp(ROW_H));
    cut_top(c, dp(2));
    draw_text(cut_left(&row, dp(72)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, name);
    Rect first = b ? cut_left(&row, floorf((rect_w(row) - dp(4)) / 2)) : row;
    bool changed = number_field(ui_id(id, i * 2), first, a, lo, hi, decimals, unit);
    if (!b) return changed;
    cut_left(&row, dp(4));
    return number_field(ui_id(id, i * 2 + 1), row, b, lo, hi, decimals, unit) || changed;
}

static void one(Rect *c, const Project *p, const Guide *old, int i)
{
    static const char *const names[] = { "", "guide.line", "guide.arc" };
    double k = unit_px(p->unit, p->dpi), most = CANVAS_MOST / k;
    int d = unit_decimals(p->unit);
    const char *unit = unit_names[p->unit];
    Guide g = *old;
    bool straight = g.shape == GUIDE_STRAIGHT;
    const char *name = straight ? g.vertical ? "guides.vertical" : "guides.horizontal" : g.sweep >= 360 ? "guide.circle" : names[g.shape];
    Rect row = cut_top(c, dp(ROW_H));
    cut_top(c, dp(2));
    if (small_button(ui_id("delete", i), cut_right(&row, dp(ROW_H)), "clear", tr("guides.delete"), true)) edit_do((Edit){ .kind = EDIT_GUIDE_DELETE, .a = i });
    const Canvas *cv = project_canvas();
    int with = g.layer ? canvas_find_layer(cv, g.layer) : -1;
    char tip[160];
    snprintf(tip, sizeof tip, "%s: %s", tr(with < 0 ? "guide.layer" : "guide.layer.now"), cv->layer.v[with < 0 ? cv->active : with].name);
    if (icon_button(ui_id("layer", i), cut_right(&row, dp(ROW_H)), "anchor", tip, with >= 0)) edit_do((Edit){ .kind = EDIT_GUIDE_LAYER, .a = i, .b = with < 0 ? (int)canvas_layer(cv)->id : 0 });
    cut_right(&row, dp(2));
    draw_text(cut_left(&row, dp(72)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, straight ? theme.muted : theme.text, tr(name));
    if (straight) {
        double v = g.at / k;
        if (number_field(ui_id("at", i), row, &v, -most, most, d, unit)) edit_do((Edit){ .kind = EDIT_GUIDE_MOVE, .a = i, .v = v * k });
        return;
    }
    double v = g.shape == GUIDE_ARC ? g.radius / k : g.angle;
    if (g.shape == GUIDE_ARC) { if (number_field(ui_id("at", i), row, &v, 1 / k, most, d, unit)) { g.radius = v * k; put(i, g); } }
    else if (number_field(ui_id("at", i), row, &v, -360, 360, 1, "\xC2\xB0")) { g.angle = v; put(i, g); }
    double x = g.x / k, y = g.y / k;
    if (pair(c, "X, Y", "xy", i, &x, &y, -most, most, d, unit)) {
        if (x != g.x / k) g.x = x * k;
        if (y != g.y / k) g.y = y * k;
        put(i, g);
    }
    if (g.shape == GUIDE_ARC && pair(c, tr("guide.from.sweep"), "sweep", i, &g.angle, &g.sweep, -360, 360, 1, "\xC2\xB0")) put(i, g);
    cut_top(c, dp(4));
}

static void list(Rect *c, const Project *p, const Canvas *cv)
{
    static const char *const add[] = { "guides.add.vertical", "guides.add.horizontal", "guides.add.angled", "guides.add.circle" };
    double w = cv->w, h = cv->h;
    const Guide fresh[] = {
        { .vertical = true, .at = w / 2 }, { .at = h / 2 },
        { .shape = GUIDE_ANGLED, .x = w / 2, .y = h / 2, .angle = 45 },
        { .shape = GUIDE_ARC, .x = w / 2, .y = h / 2, .radius = floor(fmax(4, fmin(w * p->aspect, h)) / 4), .sweep = 360 },
    };
    for (int i = 0; i < cv->guide.n; i++) one(c, p, &cv->guide.v[i], i);
    cut_top(c, dp(ROW_GAP));
    for (int i = 0; i < 4; i += 2) {
        Rect row = cut_top(c, dp(BUTTON_H));
        float half = floorf((rect_w(row) - dp(4)) / 2);
        for (int k = i; k < i + 2; k++) {
            if (button(ui_id("add", k), cut_left(&row, half), tr(add[k]), BUTTON_PLAIN, true)) { assist.guides = true; put(-1, fresh[k]); }
            cut_left(&row, dp(4));
        }
        cut_top(c, dp(ROW_GAP));
    }
}
/* The colours that are seen over most pictures. */
static void colors(Rect *c)
{
    static const u32 v[] = { 0xFF3FB6D9, 0xFFFFFFFF, 0xFF000000, 0xFFE5534B, 0xFF6CC26C, 0xFFE8C547 };
    Rect r = cut_top(c, dp(20));
    cut_top(c, dp(ROW_GAP));
    draw_text(cut_left(&r, dp(72)), ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.muted, tr("panel.color"));
    for (int i = 0; i < COUNT(v); i++) {
        Rect b = rect_inset(cut_left(&r, dp(24)), dp(3));
        b.x1 = b.x0 + rect_h(b);
        if (assist.grid_color == v[i]) draw_rect(rect_inset(b, -dp(2)), dp(4), theme.accent);
        draw_rect(b, dp(3), v[i]);
        if (ui_act(ui_id("color", i), rect_inset(b, -dp(2))).clicked) { assist.grid_color = v[i]; ui_dirty_all(); }
    }
}

static void grid(Rect *c)
{
    const Project *p = project_current();
    title(c, "view.grid");
    flag(c, "grid.on", &assist.grid);
    flag(c, "magnet.grid", &assist.to_grid);
    cut_top(c, dp(ROW_GAP));
    if (p) {
        double k = unit_px(p->unit, p->dpi), v = assist.grid_step / k;
        if (number_field(ui_id("step", 0), labelled(c, tr("grid.step"), 100), &v, 1 / k, CANVAS_MOST / k, unit_decimals(p->unit), unit_names[p->unit])) assist.grid_step = fmax(1, v * k);
    }
    number_field(ui_id("parts", 0), labelled(c, tr("grid.parts"), 100), &assist.grid_parts, 1, 32, 0, "");
    slider(ui_id("strength", 0), cut_top(c, dp(ROW_H)), tr("grid.strength"), &assist.grid_strength, 5, 100, 1, " %");
    cut_top(c, dp(ROW_GAP));
    colors(c);
    cut_top(c, dp(8));
    title(c, "view.compose");
    for (int i = 0; i < OVERLAYS; i++) {
        char key[32];
        snprintf(key, sizeof key, "compose.%s", overlay_ids[i]);
        flag(c, key, &assist.overlay[i]);
    }
    if (assist.overlay[OVER_SPIRAL] || assist.overlay[OVER_TRIANGLES]) {
        cut_top(c, dp(ROW_GAP));
        const char *s = tr("compose.turn");
        Rect row = cut_top(c, dp(BUTTON_H));
        if (button(ui_id("turn", 0), row, s, BUTTON_PLAIN, true)) assist.overlay_turn = (assist.overlay_turn + 1) % 4;
    }
    cut_top(c, dp(8));
}

static void draw(Rect r, void *user)
{
    (void)user;
    r = rect_inset(r, dp(8));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0;
    title(&c, "panel.guides");
    flag(&c, "view.rulers", &assist.rulers);
    flag(&c, "view.guides", &assist.guides);
    flag(&c, "guides.lock", &assist.locked);
    cut_top(&c, dp(ROW_GAP));
    if (project_canvas()) list(&c, project_current(), project_canvas());
    cut_top(&c, dp(8));
    title(&c, "magnet");
    flag(&c, "magnet.on", &assist.snap);
    slider(ui_id("range", 0), cut_top(&c, dp(ROW_H)), tr("magnet.range"), &assist.range, 1, 60, 1.5, " px");
    cut_top(&c, dp(ROW_GAP));
    slider(ui_id("force", 0), cut_top(&c, dp(ROW_H)), tr("magnet.force"), &assist.force, 0, 100, 1, " %");
    cut_top(&c, dp(ROW_GAP));
    flag(&c, "magnet.guides", &assist.to_guides);
    flag(&c, "magnet.edges", &assist.to_edges);
    flag(&c, "magnet.middle", &assist.to_middle);
    flag(&c, "magnet.strokes", &assist.strokes);
    cut_top(&c, dp(8));
    grid(&c);
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}

void panel_guides_register(void)
{
    panel_add(&(Panel){ .id = "guides", .works = true, .title = "panel.guides", .icon = "guide", .home = HOME_RIGHT, .size = 256, .draw = draw });
}
