/* The interface without a window: what the wheel, the buttons and the keys do. */
#include "canvas/length.h"
#include "canvas/view.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "jobs/jobs.h"
#include "panels/panel.h"
#include "platform/clock.h"
#include "platform/win.h"
#include "test.h"
#include "tools/tool.h"
#include "ui/menu.h"
#include "ui/values.h"

static void nothing(void) { }
static void changed(bool structure) { (void)structure; }
static void refused(const char *why) { (void)why; }

static double value = 50, big = 24;
static int choice;
static double number = 32, far_ = 100;
static Scroll down_ = { .height = 500 };
static const Project *open_;

static void controls(Rect r, void *user)
{
    static const char *const names[] = { "one", "two", "three" };
    (void)user;
    value_field(ui_id("s", 0), rect(r.x0, r.y0, 200, 22), "Red", &value, 0, 255, false, "");
    value_field(ui_id("s", 1), rect(r.x0, r.y0 + 30, 200, 22), "Size", &big, 1, 1e6, true, " px");
    dropdown(ui_id("d", 0), rect(r.x0, r.y0 + 60, 200, 22), names, 3, NULL, &choice);
    if (!open_) return;
    Rect p = rect(r.x0 + 400, r.y0, 200, 200), c = scroll_begin(ui_id("p", 0), p, &down_);
    number_field(ui_id("n", 0), rect(c.x0, r.y0, 100, 60), &number, 1, 256, 0, "");
    length_field(ui_id("n", 1), rect(c.x0, r.y0 + 60, 100, 60), open_, &far_, 600, 0, 600);
    scroll_end(ui_id("p", 0), p, &down_, 500);
}

static void layout(void)
{
    static Rect all = { 0, 200, 800, 800 };
    const Panel *p = panel_find("canvas");
    ui_view(1, rect(0, 0, 800, 200), controls, NULL);
    ui_view(2, all, p->draw, p->user);
    menu_layout();
}

static void mouse(int b, bool down, float x, float y) { ui_mouse_move(x, y); ui_mouse_button(b, down, 1); ui_frame(false); }
static void click(float x, float y) { mouse(MOUSE_LEFT, true, x, y); mouse(MOUSE_LEFT, false, x, y); }

static float brush(void) { const Tool *t = tool_current(); return t->size(t->user); }

static void wheel(bool ctrl, bool alt, float n)
{
    ui_mouse_move(400, 500);
    ui_mods(false, ctrl, alt);
    ui_mouse_wheel(n);
    ui_frame(false);
    ui_mods(false, false, false);
    ui_frame(false);
}

int main(void)
{
    jobs_start(nothing);
    paint_start(&(PaintEvents){ changed, refused });
    tools_register();
    panel_canvas_register();
    ui_init(layout, 1);
    ui_set_size(800, 800);
    Project *p = project_new("t", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("c", 600, 400, 0xFFFFFFFF, "l"), 0);
    paint_open(p);
    open_ = p;
    paint_wait();
    jobs_drain_ui();
    ui_frame(false);
    tool_choose("brush");

    /* the tools come by families, and one that says nothing, as those of the extensions, paints */
    int seen = 0, last = -1;
    tool_add(&(Tool){ .id = "other", .name = "other", .owner = &seen });
    for (int i = 0; i < tool_count(); i++) if ((int)tool_at(i)->family != last) { last = (int)tool_at(i)->family; CHECK(!(seen >> last & 1)); seen |= 1 << last; }
    CHECK(seen == (1 << TOOL_FAMILIES) - 1 && tool_at(0)->family == TOOLS_GUIDES);
    CHECK(!strcmp(tool_at(tool_count() - 1)->id, "zoom"));
    tools_remove_owner(&seen);

    /* Ctrl and Alt zoom, and the brush stays as it was; its size is for Alt with the right button */
    float size = brush();
    for (int alt = 0; alt < 2; alt++) {
        float zoom = view_now.zoom;
        wheel(!alt, alt, 1);
        CHECK(view_now.zoom > zoom && brush() == size);
        wheel(!alt, alt, -1);
        CHECK(fabsf(view_now.zoom - zoom) < 1e-4f && brush() == size);
    }
    float zoom = view_now.zoom, oy = view_now.oy;
    for (int way = -1; way < 2; way += 2) {     /* never less than a pixel, and with no end to the large ones */
        for (int i = 0; i < 12; i++) {
            ui_mods(false, false, true);
            mouse(MOUSE_RIGHT, true, 550, 500);
            ui_mouse_move(550.f + (float)way * 400, 500);
            ui_frame(false);
            mouse(MOUSE_RIGHT, false, 550.f + (float)way * 400, 500);
        }
        CHECK(way < 0 ? brush() == 1 : brush() > 2000);
    }
    ui_mods(false, false, false);
    CHECK(view_now.zoom == zoom && view_now.oy == oy);
    wheel(false, false, 1);
    CHECK(view_now.zoom == zoom && view_now.oy > oy);

    /* dragging with the wheel: Alt zooms, Ctrl turns, and what is under the pointer is right in any case */
    view_home();
    ui_frame(false);
    View fit_ = view_now;
    float px = view_back_x(550, 500), py = view_back_y(550, 500);
    ui_mods(false, false, true);
    mouse(MOUSE_MIDDLE, true, 550, 500);
    ui_mouse_move(650, 500);
    ui_frame(false);
    CHECK(view_now.zoom > fit_.zoom && fabsf(view_x(px, py) - 550) < 1 && fabsf(view_y(px, py) - 500) < 1);
    ui_mouse_move(500, 500);
    ui_frame(false);
    CHECK(view_now.zoom < fit_.zoom);
    mouse(MOUSE_MIDDLE, false, 550, 500);
    CHECK(fabsf(view_now.zoom - fit_.zoom) < 1e-5f && !view_now.angle);     /* back where it began, as it was */
    ui_mods(false, true, false);
    Rect b = view_now.box;
    float mx = (b.x0 + b.x1) / 2, my = (b.y0 + b.y1) / 2;
    mouse(MOUSE_MIDDLE, true, mx + 100, my);
    ui_mouse_move(mx + 60, my + 60);
    ui_frame(false);
    CHECK(fabsf(view_now.angle - 45) < .2f);
    ui_mouse_move(mx + 1, my + 100);
    ui_frame(false);
    CHECK(view_now.angle == 90 && view_now.c == 0 && view_now.s == 1);
    ui_mouse_move(mx - 100, my + 20);
    ui_frame(false);
    mouse(MOUSE_MIDDLE, false, mx - 100, my + 20);
    CHECK(view_now.angle > 160 && view_now.angle < 175 && view_now.zoom == fit_.zoom);
    for (int i = 0; i < 50; i++) {
        float x = (float)(i * 37 % 600), y = (float)(i * 91 % 400), sx = view_x(x, y), sy = view_y(x, y);
        if (fabsf(view_back_x(sx, sy) - x) > .01f || fabsf(view_back_y(sx, sy) - y) > .01f) { CHECK(!"there and back"); break; }
    }
    ui_mods(false, false, false);
    ui_mouse_move(300, 600);
    ui_mouse_button(MOUSE_MIDDLE, true, 2);
    ui_frame(false);
    mouse(MOUSE_MIDDLE, false, 300, 600);
    CHECK(!memcmp(&view_now, &fit_, sizeof fit_));

    /* what a click changes is still to be drawn, and the loop has to know: no other thing may come after it */
    ui_frame(true);
    CHECK(!ui_pending());
    click(20, 70);
    CHECK(menu_is_open() && ui_pending());
    ui_frame(true);
    CHECK(!ui_pending());
    /* the right one runs nothing, wherever the menu is */
    int was = choice;
    mouse(MOUSE_RIGHT, true, 20, 125);
    mouse(MOUSE_RIGHT, false, 20, 125);
    CHECK(choice == was);
    menu_close();
    ui_frame(true);

    /* the name is dragged, the number is not: by steps, and ten times slower with Alt */
    mouse(MOUSE_LEFT, true, 20, 10);
    CHECK(value == 50);
    ui_mouse_move(60, 10);
    ui_frame(false);
    CHECK(value == 90);
    ui_mods(false, false, true);
    ui_mouse_move(80, 10);
    ui_frame(false);
    CHECK(value == 92);
    ui_mods(false, false, false);
    ui_mouse_move(900, 10);
    ui_frame(false);
    CHECK(value == 255);
    ui_mouse_move(890, 10);                         /* and back at once, not after undoing what was left over */
    ui_frame(false);
    CHECK(value == 245);
    mouse(MOUSE_LEFT, false, 890, 10);
    CHECK(!ui_active() && !ui_typing());
    /* what grows has no end in sight, and comes back to where it was */
    mouse(MOUSE_LEFT, true, 20, 40);
    ui_mouse_move(620, 40);
    ui_frame(false);
    printf("input    a size of 24 px dragged 600 px: %.0f px\n", big);
    CHECK(big > 10000);
    ui_mouse_move(20, 40);
    ui_frame(false);
    CHECK(big == 24);
    mouse(MOUSE_LEFT, false, 20, 40);
    /* typed: what does not fit is the nearest that does */
    static const struct { const char *text; double want; } typed[] = { { "900", 255 }, { "-3", 0 }, { "128", 128 }, { "nada", 128 } };
    for (int i = 0; i < COUNT(typed); i++) {
        ui_frame(false);
        click(195, 10);
        CHECK(ui_typing());
        for (const char *s = typed[i].text; *s; s++) ui_char((u32)*s);
        ui_frame(false);
        ui_key(VK_RETURN);
        ui_frame(false);
        ui_frame(false);
        CHECK(value == typed[i].want && !ui_typing());
    }

    /* over a number, the wheel goes on scrolling the panel; only with Ctrl does it change it */
    for (int i = 0; i < 2; i++) {
        double *v = i ? &far_ : &number, v0 = *v;
        float y0 = down_.y;
        ui_mouse_move(450, 30 + (float)i * 60);
        ui_mouse_wheel(-1);
        ui_frame(false);
        CHECK(*v == v0 && down_.y > y0);
        y0 = down_.y;
        ui_mods(false, true, false);
        ui_mouse_wheel(-1);
        ui_frame(false);
        ui_mods(false, false, false);
        CHECK(*v == v0 - 1 && down_.y == y0);
    }

    /* a list opens and closes with each click, however fast */
    double t = clock_now();
    for (int i = 0; i < 40; i++) {
        ui_mouse_move(100, 70);
        ui_mouse_button(MOUSE_LEFT, true, i % 2 + 1);
        if (i % 3) ui_frame(false);                 /* sometimes both come in the same frame */
        ui_mouse_button(MOUSE_LEFT, false, 1);
        ui_frame(false);
        CHECK(menu_is_open() == !(i & 1));
    }
    printf("input    40 clicks on a list: %.2f ms each\n", (clock_now() - t) * 1000 / 40);
    click(100, 70);
    click(60, 70 + 20 + 24 + 12);                   /* the second one */
    ui_frame(false);
    CHECK(!menu_is_open() && choice == 1);
    open_ = NULL;
    paint_open(NULL);
    paint_wait();
    paint_stop();
    jobs_stop();
    return REPORT("input");
}
