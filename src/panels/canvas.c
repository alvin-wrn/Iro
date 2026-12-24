/* The canvas: only the tiles in view have a texture, and only those that changed
   are sent again. */
#include "panels/canvas.h"
#include "app/app.h"
#include "app/commands.h"
#include "doc/paint.h"
#include "dock/dock.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "tools/tool.h"
#include "ui/widgets.h"

typedef struct { u32 tex; LONG rev; u32 epoch; bool paper, seen; } Shown;

static u32 shown_doc;                   /* its id; 0 = none */
static Shown *shown;
static int nshown;
static Rect box;                        /* the panel, on the window */
static float zoom = 1, ox, oy;          /* the corner of the picture, from that of the panel */
static bool fit_soon, hand;

float canvas_scale(void) { return zoom; }
void canvas_hand(bool on) { if (hand != on) { hand = on; ui_dirty_all(); } }

static void keep_near(void)
{
    const Doc *d = doc_current();
    if (!d) return;
    float m = dp(48), w = (float)d->w * zoom, h = (float)d->h * zoom;
    ox = floorf(fclamp(ox, m - w, rect_w(box) - m) + .5f);
    oy = floorf(fclamp(oy, m - h, rect_h(box) - m) + .5f);
}

void canvas_pan(float dx, float dy)
{
    ox += dx;
    oy += dy;
    keep_near();
    ui_dirty_all();
}

void canvas_zoom(float k, float sx, float sy)
{
    float z = fclamp(zoom * k, .02f, 64);
    if (fabsf(z - 1) < .04f) z = 1;
    float px = sx - box.x0, py = sy - box.y0;
    ox = px - (px - ox) * z / zoom;
    oy = py - (py - oy) * z / zoom;
    zoom = z;
    keep_near();
    ui_dirty_all();
}

void canvas_zoom_center(float k) { canvas_zoom(k, (box.x0 + box.x1) / 2, (box.y0 + box.y1) / 2); }
void canvas_actual_size(void) { canvas_zoom_center(1 / zoom); }

void canvas_fit(void)
{
    const Doc *d = doc_current();
    if (!d || rect_empty(box)) return;
    float m = dp(28);
    zoom = fclamp(fmin2((rect_w(box) - 2 * m) / (float)d->w, (rect_h(box) - 2 * m) / (float)d->h), .02f, 1);
    ox = floorf((rect_w(box) - (float)d->w * zoom) / 2);
    oy = floorf((rect_h(box) - (float)d->h * zoom) / 2);
    ui_dirty_all();
}

void canvas_new(int w, int h, u32 paper)
{
    fit_soon = true;
    dock_open("canvas");
    paint_open(doc_new(w, h, paper));
}

/* ---- the picture ---- */

static void forget_tiles(const Doc *d)
{
    for (int i = 0; i < nshown; i++) texture_free(shown[i].tex);
    mem_free(shown);
    nshown = d ? d->tw * d->th : 0;
    shown = nshown ? mem_alloc((size_t)nshown * sizeof *shown) : NULL;
    shown_doc = d ? d->id : 0;
}

/* False if the tile could not be read now and what is shown is old. */
static bool refresh(const Doc *d, int i)
{
    Tile *t = &d->tiles[i];
    Shown *s = &shown[i];
    bool ready = s->tex || s->paper;
    if (ready && s->rev == t->rev && (s->paper || s->epoch == texture_epoch())) return true;
    if (!TryAcquireSRWLockShared(&t->lock)) return false;
    if (t->px) {
        if (!s->tex) s->tex = texture_new();
        texture_set(s->tex, TILE, TILE, TILE_LEVELS, t->px);
        s->epoch = texture_epoch();
        s->paper = false;
    } else {
        texture_free(s->tex);
        s->tex = 0;
        s->paper = true;
    }
    s->rev = t->rev;
    ReleaseSRWLockShared(&t->lock);
    return true;
}

static void picture(const Doc *d, Rect r)
{
    Rect page = { r.x0 + ox, r.y0 + oy, r.x0 + ox + (float)d->w * zoom, r.y0 + oy + (float)d->h * zoom };
    page.x1 = fmax2(page.x0 + 1, floorf(page.x1 + .5f));
    page.y1 = fmax2(page.y0 + 1, floorf(page.y1 + .5f));
    draw_shadow(page, 0, dp(14));
    if (d->paper >> 24 != 255) draw_checker(page, dp(8));
    clip_push(page);
    Rect see = rect_and(page, r);
    float step = TILE * zoom;
    int x0 = imax(0, (int)floorf((see.x0 - page.x0) / step)), x1 = imin(d->tw - 1, (int)floorf((see.x1 - page.x0) / step));
    int y0 = imax(0, (int)floorf((see.y0 - page.y0) / step)), y1 = imin(d->th - 1, (int)floorf((see.y1 - page.y0) / step));
    bool late = false;
    for (int i = 0; i < nshown; i++) shown[i].seen = false;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int i = y * d->tw + x;
            late |= !refresh(d, i);
            Shown *s = &shown[i];
            s->seen = true;
            /* whole pixels, shared by neighbours, so that no seam shows */
            Rect t = { floorf(page.x0 + (float)x * step + .5f), floorf(page.y0 + (float)y * step + .5f),
                       floorf(page.x0 + (float)(x + 1) * step + .5f), floorf(page.y0 + (float)(y + 1) * step + .5f) };
            if (s->tex) draw_image(t, (Rect){ 0, 0, 1, 1 }, s->tex, (u32)s->rev, zoom >= 1);
            else if (d->paper >> 24 == 255) draw_rect(t, 0, d->paper);
        }
    clip_pop();
    /* out of view: no texture, unless it is likely to come back at once */
    for (int i = 0; i < nshown; i++) {
        int x = i % d->tw, y = i / d->tw;
        if (!shown[i].seen && shown[i].tex && (x < x0 - 1 || x > x1 + 1 || y < y0 - 1 || y > y1 + 1)) { texture_free(shown[i].tex); shown[i] = (Shown){ 0 }; }
    }
    if (late) ui_wake_after(.003);
}

static ToolEvent event(Rect r)
{
    return (ToolEvent){ (in.x - r.x0 - ox) / zoom, (in.y - r.y0 - oy) / zoom, in.x, in.y, in.shift, in.ctrl, in.alt };
}

static void empty(Rect r)
{
    float cx = floorf((r.x0 + r.x1) / 2), cy = floorf((r.y0 + r.y1) / 2);
    const char *label = tr("canvas.new");
    float w = button_width(label);
    draw_text((Rect){ r.x0, cy - dp(44), r.x1, cy - dp(16) }, ALIGN_CENTER, FONT_REGULAR, TEXT_BODY, theme.muted, tr("canvas.none"));
    if (button(ui_id("new", 0), rect(cx - floorf(w / 2), cy, w, dp(34)), label, BUTTON_PRIMARY, true)) command_run("file.new");
}

static void draw(Rect r, void *user)
{
    static bool panning, drawing;
    static float lx, ly;
    (void)user;
    r = rect_inset(r, dp(5));
    r.y0 -= dp(5);
    const Doc *d = doc_current();
    bool moved = memcmp(&box, &r, sizeof r) != 0;
    box = r;
    draw_rect(r, dp(7), theme.pasteboard);
    if ((d ? d->id : 0) != shown_doc) forget_tiles(d);
    if (!d) { empty(r); return; }
    if (fit_soon) { fit_soon = false; canvas_fit(); }
    else if (moved) keep_near();

    bool over = ui_over(r);
    const Tool *tool = tool_current(), *held = NULL;
    static char held_id[64];
    if (over && in.wheel != 0) {
        if (in.ctrl || in.alt) canvas_zoom(powf(1.2f, in.wheel), in.x, in.y);
        else if (in.shift) canvas_pan(in.wheel * dp(64), 0);
        else canvas_pan(0, in.wheel * dp(64));
    }
    if (over && (in.pressed[MOUSE_MIDDLE] || (hand && in.pressed[MOUSE_LEFT]))) { panning = true; lx = in.x; ly = in.y; }
    Act a = ui_act(ui_id("picture", 0), r);
    if (panning) {
        if (in.x != lx || in.y != ly) canvas_pan(in.x - lx, in.y - ly);
        lx = in.x;
        ly = in.y;
        if (!in.down[MOUSE_MIDDLE] && !in.down[MOUSE_LEFT]) panning = false;
    } else {
        ToolEvent e = event(r);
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
        }
        lx = in.x;
        ly = in.y;
    }
    if (over && in.released[MOUSE_RIGHT]) command_menu("canvas", (Rect){ in.x, in.y, in.x, in.y });

    clip_push(r);
    picture(d, r);
    if (over || drawing) {
        float size = tool->size ? tool->size(tool->user) * zoom : 0;
        if (hand || panning) ui_set_cursor(CURSOR_HAND);
        else if (size >= 6) {
            ui_set_cursor(CURSOR_NONE);
            draw_arc(in.x, in.y, size / 2 + 1, 1, 0, 7, 0xB0FFFFFF);
            draw_arc(in.x, in.y, size / 2 + 2, 1, 0, 7, 0x90000000);
        } else ui_set_cursor(tool->size ? CURSOR_CROSS : tool->cursor);
    }
    clip_pop();
}

void panel_canvas_register(void)
{
    panel_add(&(Panel){ .id = "canvas", .title = "panel.canvas", .icon = "canvas", .home = HOME_CENTER, .size = 800, .draw = draw });
}
