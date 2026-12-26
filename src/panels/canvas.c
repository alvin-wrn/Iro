/* The canvas panel: what the mouse does over the picture, and what is drawn on it. */
#include "app/commands.h"
#include "canvas/ants.h"
#include "canvas/assist.h"
#include "canvas/draft.h"
#include "canvas/grid.h"
#include "canvas/insight.h"
#include "canvas/guides.h"
#include "canvas/handles.h"
#include "canvas/picture.h"
#include "canvas/rulers.h"
#include "canvas/snap.h"
#include "canvas/ties.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "tools/tool.h"
#include "ui/widgets.h"

#define STRIP 22.f

static bool panning, drawing, picking;
/* Alt and the right button: sideways it makes the brush larger or smaller, where it was pressed. */
static struct { bool on; float x, y, last, size; } sizing;

/* What dragging with the wheel pressed does: it moves the view; with Alt it zooms, in when it goes away
   from the middle of the view and out when it comes near; with Ctrl it turns it. Two clicks: all of it, straight. */
static struct { enum { WHEEL_PAN, WHEEL_ZOOM, WHEEL_TURN } way; View was; float x, y; } wheel;

static float from_middle(float x, float y, float *angle)
{
    const Rect b = view_now.box;
    float dx = x - (b.x0 + b.x1) / 2, dy = y - (b.y0 + b.y1) / 2;
    if (angle) *angle = atan2f(dy, dx) * 180 / IRO_PI;
    return hypotf(dx, dy);
}

static void wheel_begin(void)
{
    wheel.way = !in.down[MOUSE_MIDDLE] ? WHEEL_PAN : in.alt ? WHEEL_ZOOM : in.ctrl ? WHEEL_TURN : WHEEL_PAN;
    wheel.was = view_now;
    wheel.x = in.x;
    wheel.y = in.y;
    if (in.pressed[MOUSE_MIDDLE] && in.clicks == 2 && wheel.way == WHEEL_PAN) view_home();
}

static void wheel_drag(float dx, float dy)
{
    float a, b;
    if (wheel.way == WHEEL_PAN) { view_pan(dx, dy); return; }
    float r0 = from_middle(wheel.x, wheel.y, &a), r = from_middle(in.x, in.y, &b);
    if (wheel.way == WHEEL_ZOOM) { view_zoom_from(&wheel.was, expf((r - r0) / dp(150)), wheel.x, wheel.y); return; }
    if (r < dp(8)) return;              /* so near the middle there is no angle */
    float to = wheel.was.angle + b - a, square = floorf(to / 90 + .5f) * 90;
    to = in.shift ? floorf(to / 15 + .5f) * 15 : fabsf(to - square) < 2 ? square : floorf(to * 10 + .5f) / 10;
    view_turn_from(&wheel.was, to - wheel.was.angle);
}

static void wheel_note(void)
{
    char s[32];
    if (!panning || wheel.way == WHEEL_PAN) return;
    if (wheel.way == WHEEL_ZOOM) snprintf(s, sizeof s, "%.3g %%", (double)(view_now.zoom * 100)); else snprintf(s, sizeof s, "%g\xC2\xB0", (double)view_now.angle);
    view_note(s);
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

/* Each pixel is one of the edge: it goes with the pointer. Ten times finer with Shift. */
static void size_drag(const Tool *tool)
{
    sizing.size = fmax2(1, sizing.size + 2 * (in.x - sizing.last) / view_now.zoom * (in.shift ? .1f : 1));
    sizing.last = in.x;
    tool->resize(tool->user, sizing.size);
}

static ToolEvent event(void) { return (ToolEvent){ view_back_x(in.x, in.y), view_back_y(in.x, in.y), in.x, in.y, in.shift, in.ctrl, in.alt, in.pressure, in.eraser }; }

static void mouse(Rect box, bool taken)
{
    static float lx, ly;
    static char held_id[64];
    const Tool *tool = tool_current(), *held = NULL;
    bool over = ui_over(box);
    if (over && in.wheel != 0) {
        float s = in.alt && !in.ctrl && tool->size && tool->resize ? tool->size(tool->user) : 0;
        /* one pixel at least, so that small ones change too */
        if (s > 0) tool->resize(tool->user, s + in.wheel * fmax2(1, s * .1f));
        else if (in.ctrl || in.alt) view_zoom(powf(1.2f, in.wheel), in.x, in.y);
        else if (in.shift) view_pan(in.wheel * dp(64), 0);
        else view_pan(0, in.wheel * dp(64));
    }
    if (over && !drawing && (in.pressed[MOUSE_MIDDLE] || (view_has_hand() && in.pressed[MOUSE_LEFT]))) { panning = true; lx = in.x; ly = in.y; wheel_begin(); }
    if (panning) {
        ui_act(ui_id("picture", 0), box);
        if (in.x != lx || in.y != ly) wheel_drag(in.x - lx, in.y - ly);
        lx = in.x;
        ly = in.y;
        if (!in.down[MOUSE_MIDDLE] && !in.down[MOUSE_LEFT]) panning = false;
        return;
    }
    if (over && in.pressed[MOUSE_RIGHT] && in.alt && !drawing && !draft_on() && tool->size && tool->resize && tool->size(tool->user) > 0) {
        sizing.on = true;
        sizing.x = sizing.last = in.x;
        sizing.y = in.y;
        sizing.size = tool->size(tool->user);
        ui_grab(ui_id("picture", 0));
    }
    if (sizing.on) {
        ui_act(ui_id("picture", 0), box);
        if (in.x != sizing.last && tool->resize) size_drag(tool);
        lx = in.x;
        ly = in.y;
        return;
    }
    Act a = taken ? (Act){ 0 } : ui_act(ui_id("picture", 0), box);
    ToolEvent e = event();
    /* Ctrl takes the colour of what is seen there, whatever the tool */
    if (a.pressed && in.ctrl) picking = true;
    if (picking) {
        tool_pick_color(e.x, e.y);
        if (!in.down[MOUSE_LEFT]) picking = false;
        lx = in.x;
        ly = in.y;
        return;
    }
    if (a.pressed) {
        snprintf(held_id, sizeof held_id, "%s", tool->id);
        drawing = true;
        ties.chosen = 0;
        if (tool->down) tool->down(&e, tool->user);
    }
    /* whatever happens to the choice, the stroke ends with the tool that began it */
    for (int i = 0; i < tool_count(); i++) if (!strcmp(tool_at(i)->id, held_id)) held = tool_at(i);
    if (drawing && !a.pressed && held && held->move) {
        for (int i = 0; held->every && i < in.ntrail; i++) {
            ToolEvent p = e;
            p.sx = in.trail[i].x;
            p.sy = in.trail[i].y;
            p.x = view_back_x(p.sx, p.sy);
            p.y = view_back_y(p.sx, p.sy);
            p.pressure = in.trail[i].pressure;
            held->move(&p, held->user);
        }
        if ((e.sx != lx || e.sy != ly) && !(held->every && in.ntrail)) held->move(&e, held->user);
    }
    if (drawing && !in.down[MOUSE_LEFT]) {
        drawing = false;
        if (held && held->up) held->up(&e, held->user);
        snap_release();
    }
    lx = in.x;
    ly = in.y;
}

/* The colour that would be taken, by the pointer. */
static void dropper(void)
{
    u32 c;
    ui_set_cursor(CURSOR_CROSS);
    Rect r = rect(in.x + dp(12), in.y + dp(12), dp(44), dp(22));
    draw_rect(r, dp(3), theme.popup);
    draw_icon(cut_left(&r, dp(22)), "eyedropper", 14, theme.text);
    if (picture_pick(project_canvas(), (int)floorf(view_back_x(in.x, in.y)), (int)floorf(view_back_y(in.x, in.y)), &c)) draw_rect(rect_inset(r, dp(4)), dp(2), c | 0xFF000000);
}

static void pointer(const Tool *tool, float cx, float cy)
{
    float size = tool->size ? tool->size(tool->user) * view_now.zoom : 0;
    if (view_has_hand() || panning) ui_set_cursor(CURSOR_HAND);
    else if (picking || (in.ctrl && !drawing && !sizing.on)) dropper();
    else if (size >= 6) {
        ui_set_cursor(CURSOR_NONE);
        float ax = view_aspect();
        const float (*edge)[4] = NULL;
        int pieces = tool->outline ? tool->outline(tool->user, &edge) : 0;
        for (int pass = 0; pass < 2; pass++) for (int i = 0; i < pieces; i++) {
            float at[4];
            for (int q = 0; q < 4; q += 2) {
                float x = edge[i][q] * size * ax / 2, y = edge[i][q + 1] * size / 2;
                at[q] = cx + x * view_now.c - y * view_now.s;
                at[q + 1] = cy + x * view_now.s + y * view_now.c;
            }
            draw_line(at[0], at[1], at[2], at[3], pass ? 1 : 2.5f, pass ? 0xD0FFFFFF : 0x60000000);
        }
        if (pieces) return;
        for (int k = 0; ax != 1 && k < 72; k++) {
            float t = (float)k * IRO_PI / 36, dx = cosf(t) * size * ax / 2, dy = sinf(t) * size / 2;
            float x = floorf(cx + dx * view_now.c - dy * view_now.s), y = floorf(cy + dx * view_now.s + dy * view_now.c);
            draw_rect(rect(x, y, 2, 2), 1, k % 2 ? 0xC0FFFFFF : 0xA0000000);
        }
        if (ax != 1) return;
        draw_arc(cx, cy, size / 2 + 1, 1, 0, 7, 0xB0FFFFFF);
        draw_arc(cx, cy, size / 2 + 2, 1, 0, 7, 0x90000000);
    } else ui_set_cursor(tool->size ? CURSOR_CROSS : tool->cursor);
}

static void draw(Rect r, void *user)
{
    (void)user;
    const Project *p = project_current();
    const Canvas *c = project_canvas();
    if (!c) { picture_forget(); panning = drawing = picking = sizing.on = false; return; }
    if (p->canvas.n > 1) strip(cut_top(&r, dp(STRIP)), p);
    Rect top = { 0 }, left = { 0 }, corner = { 0 };
    if (assist.rulers) {
        top = cut_top(&r, dp(RULER));
        left = cut_left(&r, dp(RULER));
        corner = cut_left(&top, dp(RULER));
    }
    view_place(c, r);
    const Tool *tool = tool_current();
    bool draws = !strncmp(tool->id, "guide", 5), relates = !strncmp(tool->id, "relate", 6), taking = !draft_on() && (draws || relates || !strcmp(tool->id, "move"));
    bool idle = !panning && !drawing && !picking && !sizing.on && !view_has_hand(), framing = handles_mouse(c, idle);
    idle &= !framing && !in.ctrl;
    bool tying = taking && ties_mouse(p, c, idle);
    bool guiding = guides_mouse(p, c, top, left, corner, idle && !tying, !taking || relates ? TAKE_NONE : draws ? TAKE_CHOSEN : TAKE_ALL) || tying || framing;
    mouse(r, guiding);
    bool sized = sizing.on;
    if (sizing.on && !in.down[MOUSE_RIGHT]) sizing.on = false;
    if (sized) { }                      /* that was not to open the menu */
    else if (ui_over(r) && in.released[MOUSE_RIGHT] && draft_on()) draft_end(true);
    else if (ui_over(r) && in.released[MOUSE_RIGHT] && pen_is_open()) pen_end(true);
    else if (ui_over(r) && in.released[MOUSE_RIGHT] && !guiding) command_menu("canvas", (Rect){ in.x, in.y, in.x, in.y });

    clip_push(r);
    draw_rect(r, 0, theme.pasteboard);
    picture_draw(c);
    insight_draw(c);
    grid_draw(c);
    ants_draw(c);
    guides_draw(p, c, taking);
    ties_draw(p, c, taking);
    handles_draw(p, c);
    ToolEvent e = event();
    if (!guiding && (ui_over(r) || drawing || sized)) pointer(tool, sized ? sizing.x : in.x, sized ? sizing.y : in.y);
    if (tool->over) tool->over(&e, !guiding && !panning && !view_has_hand() && !in.ctrl && !picking && !sized && ui_over(r), tool->user);
    if (sized) { char s[32]; snprintf(s, sizeof s, "%.4g px", (double)tool->size(tool->user)); view_note(s); }
    wheel_note();
    clip_pop();
    if (assist.rulers) rulers_draw(p, top, left, corner);
}

static void visible(bool on) { if (!on) tool_rest(); }

void panel_canvas_register(void)
{
    panel_add(&(Panel){ .id = "canvas", .works = true, .title = "panel.canvas", .icon = "canvas", .home = HOME_CENTER, .plain = true, .size = 800, .draw = draw, .visible = visible });
}
