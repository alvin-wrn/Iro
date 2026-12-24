/* The canvas panel: what the mouse does over the picture, and what is drawn on it. */
#include "app/commands.h"
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "canvas/picture.h"
#include "canvas/rulers.h"
#include "canvas/snap.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "tools/tool.h"
#include "ui/widgets.h"

#define STRIP 22.f

static bool panning, drawing;

static void nothing(Rect r)
{
    draw_rect(r, 0, theme.pasteboard);
    float cx = floorf((r.x0 + r.x1) / 2), cy = floorf((r.y0 + r.y1) / 2);
    const char *label = tr("project.new"), *open = tr("project.open");
    float w = button_width(label), o = button_width(open), x = cx - floorf((w + o + dp(6)) / 2);
    draw_text((Rect){ r.x0, cy - dp(30), r.x1, cy - dp(8) }, ALIGN_CENTER, FONT_REGULAR, TEXT_BODY, theme.muted, tr("project.none"));
    if (button(ui_id("new", 0), rect(x, cy, w, dp(BUTTON_H)), label, BUTTON_PRIMARY, true)) command_run("file.new");
    if (button(ui_id("open", 0), rect(x + w + dp(6), cy, o, dp(BUTTON_H)), open, BUTTON_PLAIN, true)) command_run("file.open");
}

/* The canvases of the project, when there are several. */
static void strip(Rect r, const Project *p)
{
    draw_rect(r, 0, theme.surface);
    Rect add = cut_right(&r, dp(STRIP));
    float room = rect_w(r) / (float)p->canvas.n;
    for (int i = 0; i < p->canvas.n; i++) {
        const Canvas *c = p->canvas.v[i];
        Rect t = cut_left(&r, floorf(fmin2(room, text_dp(FONT_REGULAR, TEXT_SMALL, c->name) + dp(20))));
        bool on = i == p->active;
        Act a = ui_act(ui_id("canvas", (int)c->id), t);
        if (on || a.hot) draw_rect(t, 0, on ? theme.pasteboard : theme.raised);
        draw_text((Rect){ t.x0 + dp(8), t.y0, t.x1 - dp(6), t.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, on ? theme.accent : theme.muted, c->name);
        if ((a.pressed || a.menu) && !on) edit_do((Edit){ .kind = EDIT_CANVAS_CHOOSE, .canvas = c->id });
        if (a.menu) command_menu("image", (Rect){ in.x, in.y, in.x, in.y });
    }
    if (small_button(ui_id("add", 0), add, "plus", tr("image.add"), true)) command_run("image.add");
}

static ToolEvent event(void) { return (ToolEvent){ view_back_x(in.x), view_back_y(in.y), in.x, in.y, in.shift, in.ctrl, in.alt }; }

static void mouse(Rect box, bool taken)
{
    static float lx, ly;
    static char held_id[64];
    const Tool *tool = tool_current(), *held = NULL;
    bool over = ui_over(box);
    if (over && in.wheel != 0) {
        if (in.ctrl || in.alt) view_zoom(powf(1.2f, in.wheel), in.x, in.y);
        else if (in.shift) view_pan(in.wheel * dp(64), 0);
        else view_pan(0, in.wheel * dp(64));
    }
    if (over && !drawing && (in.pressed[MOUSE_MIDDLE] || (view_has_hand() && in.pressed[MOUSE_LEFT]))) { panning = true; lx = in.x; ly = in.y; }
    if (panning) {
        ui_act(ui_id("picture", 0), box);
        if (in.x != lx || in.y != ly) view_pan(in.x - lx, in.y - ly);
        lx = in.x;
        ly = in.y;
        if (!in.down[MOUSE_MIDDLE] && !in.down[MOUSE_LEFT]) panning = false;
        return;
    }
    Act a = taken ? (Act){ 0 } : ui_act(ui_id("picture", 0), box);
    ToolEvent e = event();
    if (a.pressed) {
        snprintf(held_id, sizeof held_id, "%s", tool->id);
        drawing = true;
        if (tool->down) tool->down(&e, tool->user);
    }
    /* whatever happens to the choice, the stroke ends with the tool that began it */
    for (int i = 0; i < tool_count(); i++) if (!strcmp(tool_at(i)->id, held_id)) held = tool_at(i);
    if (drawing && !a.pressed && held && held->move && (e.sx != lx || e.sy != ly)) held->move(&e, held->user);
    if (drawing && !in.down[MOUSE_LEFT]) {
        drawing = false;
        if (held && held->up) held->up(&e, held->user);
        snap_release();
    }
    lx = in.x;
    ly = in.y;
}

static void pointer(const Tool *tool)
{
    float size = tool->size ? tool->size(tool->user) * view_now.zoom : 0;
    if (view_has_hand() || panning) ui_set_cursor(CURSOR_HAND);
    else if (size >= 6) {
        ui_set_cursor(CURSOR_NONE);
        draw_arc(in.x, in.y, size / 2 + 1, 1, 0, 7, 0xB0FFFFFF);
        draw_arc(in.x, in.y, size / 2 + 2, 1, 0, 7, 0x90000000);
    } else ui_set_cursor(tool->size ? CURSOR_CROSS : tool->cursor);
}

static void draw(Rect r, void *user)
{
    (void)user;
    const Project *p = project_current();
    const Canvas *c = project_canvas();
    if (!c) { picture_forget(); panning = drawing = false; nothing(r); return; }
    if (p->canvas.n > 1) strip(cut_top(&r, dp(STRIP)), p);
    Rect top = { 0 }, left = { 0 }, corner = { 0 };
    if (assist.rulers) {
        top = cut_top(&r, dp(RULER));
        left = cut_left(&r, dp(RULER));
        corner = cut_left(&top, dp(RULER));
    }
    view_place(c, r);
    const Tool *tool = tool_current();
    bool guiding = guides_mouse(p, c, top, left, !panning && !drawing && !view_has_hand(), in.ctrl || !strcmp(tool->id, "move"));
    mouse(r, guiding);
    if (ui_over(r) && in.released[MOUSE_RIGHT]) command_menu("canvas", (Rect){ in.x, in.y, in.x, in.y });

    clip_push(r);
    draw_rect(r, 0, theme.pasteboard);
    picture_draw(c);
    guides_draw(p, c);
    if (!guiding && (ui_over(r) || drawing)) pointer(tool);
    clip_pop();
    if (assist.rulers) rulers_draw(p, top, left, corner);
}

void panel_canvas_register(void)
{
    panel_add(&(Panel){ .id = "canvas", .title = "panel.canvas", .icon = "canvas", .home = HOME_CENTER, .size = 800, .draw = draw });
}
