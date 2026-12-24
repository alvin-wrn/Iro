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

static void list(Rect *c, const Project *p, const Canvas *cv)
{
    double k = unit_px(p->unit, p->dpi);
    for (int i = 0; i < cv->guide.n; i++) {
        const Guide *g = &cv->guide.v[i];
        Rect row = cut_top(c, dp(ROW_H));
        cut_top(c, dp(2));
        if (small_button(ui_id("delete", i), cut_right(&row, dp(ROW_H)), "clear", tr("guides.delete"), true)) edit_do((Edit){ .kind = EDIT_GUIDE_DELETE, .a = i });
        draw_text(cut_left(&row, dp(72)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(g->vertical ? "guides.vertical" : "guides.horizontal"));
        double v = g->at / k, most = CANVAS_MOST / k;
        if (number_field(ui_id("at", i), row, &v, -most, most, unit_decimals(p->unit), unit_names[p->unit])) edit_do((Edit){ .kind = EDIT_GUIDE_MOVE, .a = i, .v = v * k });
    }
    Rect row = cut_top(c, dp(BUTTON_H));
    float w = floorf((rect_w(row) - dp(4)) / 2);
    for (int i = 0; i < 2; i++) {
        const char *s = tr(i ? "guides.add.horizontal" : "guides.add.vertical");
        if (button(ui_id("add", i), cut_left(&row, w), s, BUTTON_PLAIN, true)) edit_do((Edit){ .kind = EDIT_GUIDE_ADD, .b = !i, .v = (i ? cv->h : cv->w) / 2.0 });
        cut_left(&row, dp(4));
    }
    cut_top(c, dp(ROW_GAP));
}

static void draw(Rect r, void *user)
{
    (void)user;
    r = rect_inset(r, dp(8));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0;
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
    title(&c, "panel.guides");
    flag(&c, "view.rulers", &assist.rulers);
    flag(&c, "view.guides", &assist.guides);
    flag(&c, "guides.lock", &assist.locked);
    cut_top(&c, dp(ROW_GAP));
    if (project_canvas()) list(&c, project_current(), project_canvas());
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}

void panel_guides_register(void)
{
    panel_add(&(Panel){ .id = "guides", .title = "panel.guides", .icon = "guide", .home = HOME_RIGHT, .size = 256, .draw = draw });
}
