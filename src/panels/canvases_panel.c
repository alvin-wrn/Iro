/* The canvases of the project. */
#include "app/commands.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "panels/thumbs.h"
#include "ui/list.h"
#include "ui/widgets.h"

#define ROW 46.f

static Scroll scroll;
static List list;

static void row(const Project *p, int i, Rect r)
{
    const Canvas *c = p->canvas.v[i];
    bool on = i == p->active;
    Act a = list_row(&list, c->id, r, r, on);
    Rect t = r, pic = rect_inset(cut_left(&t, dp(58)), dp(4));
    thumb_draw(pic, c->id, &c->surface->thumb, c->w, c->h, c->paper);
    cut_left(&t, dp(8));
    float cy = floorf((t.y0 + t.y1) / 2);
    char name[64], detail[96];
    str_copy(name, sizeof name, c->name);
    double k = unit_px(p->unit, p->dpi);
    snprintf(detail, sizeof detail, "%.4g \xC3\x97 %.4g %s", c->w / k, c->h / k, unit_names[p->unit]);
    draw_text((Rect){ t.x0, cy + dp(1), t.x1, cy + dp(16) }, ALIGN_LEFT, FONT_REGULAR, 10, theme.muted, detail);
    if (list_name(&list, c->id, (Rect){ t.x0, cy - dp(16), t.x1 - dp(4), cy }, name, sizeof name, theme.text, on)) {
        Edit e = { .kind = EDIT_CANVAS_NAME, .canvas = c->id };
        str_copy(e.text, sizeof e.text, name);
        edit_do(e);
    }
    if (a.pressed && a.twice) list_rename(&list, c->id, c->name);
    else if ((a.pressed || a.menu) && !on) edit_do((Edit){ .kind = EDIT_CANVAS_CHOOSE, .canvas = c->id });
    if (a.menu) command_menu("image", (Rect){ in.x, in.y, in.x, in.y });
}

static void draw(Rect r, void *user)
{
    (void)user;
    const Project *p = project_current();
    if (!p) { draw_text(r, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("project.none")); return; }
    r = rect_inset(r, dp(6));
    Rect foot = cut_bottom(&r, dp(24));
    if (small_button(ui_id("add", 0), cut_left(&foot, dp(26)), "plus", tr("image.add"), true)) command_run("image.add");
    if (small_button(ui_id("copy", 0), cut_left(&foot, dp(26)), "copy", tr("image.copy"), true)) command_run("image.copy");
    if (small_button(ui_id("size", 0), cut_left(&foot, dp(26)), "resize-canvas", tr("image.size"), true)) command_run("image.size");
    if (small_button(ui_id("delete", 0), cut_right(&foot, dp(26)), "trash", tr("image.delete"), p->canvas.n > 1)) command_run("image.delete");
    cut_bottom(&r, dp(4));
    Rect view = r, b = scroll_begin(ui_id("scroll", 0), view, &scroll), first = b;
    float top = b.y0;
    for (int i = 0; i < p->canvas.n; i++) {
        Rect s = cut_top(&b, dp(ROW));
        cut_top(&b, dp(1));
        if (!rect_empty(rect_and(s, view))) row(p, i, s);
    }
    u32 item;
    int slot;
    if (list_moved(&list, first, dp(ROW + 1), p->canvas.n, &item, &slot)) {
        if (slot > project_find(p, item)) slot--;
        edit_do((Edit){ .kind = EDIT_CANVAS_ORDER, .canvas = item, .a = slot });
    }
    scroll_end(ui_id("scroll", 0), view, &scroll, b.y0 - top);
}

static void visible(bool on) { if (!on) thumbs_rest(false); }

void panel_canvases_register(void)
{
    panel_add(&(Panel){ .id = "canvases", .works = true, .title = "panel.canvases", .icon = "canvases", .home = HOME_RIGHT, .size = 256, .draw = draw, .visible = visible });
}
