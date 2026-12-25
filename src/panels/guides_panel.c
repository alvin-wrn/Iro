/* How guides, the magnet and the grid work. Each guide is in the list of layers. */
#include "canvas/assist.h"
#include "canvas/guides.h"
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
    const Canvas *cv = project_canvas();
    if (cv && button(ui_id("add", 0), cut_top(&c, dp(BUTTON_H)), tr("guides.add"), BUTTON_PLAIN, true)) guides_add(guide_line(cv->w / 2., cv->h / 2., 90));
    cut_top(&c, dp(ROW_GAP));
    cut_top(&c, draw_paragraph(c, TEXT_SMALL, theme.muted, tr("guides.hint"), true));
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
