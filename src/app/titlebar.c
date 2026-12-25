/* The title bar: the logo, the menus and the buttons of the window. */
#include "app/app.h"
#include "app/commands.h"
#include "i18n/lang.h"
#include "ui/menu.h"
#include "ui/widgets.h"
#include "window/window.h"

#define VIEW 0x717Bu

static char is_setup;            /* its address marks the title bar of the first window */

static void view(Rect r, void *user)
{
    static const char *const menus[] = { "file", "edit", "image", "layer", "select", "view", "window" };
    static const char *const names[] = { "menu.file", "menu.edit", "menu.image", "menu.layer", "menu.select", "menu.view", "menu.window" };
    bool setup = user != NULL, active = window_is_active();
    draw_rect(r, 0, theme.window);
    Rect all = r, b;
    draw_icon(cut_left(&r, dp(36)), "logo", 16, active ? theme.accent : theme.muted);

    /* Windows' own order; the last one is flush with the corner */
    Act close = ui_act(ui_id("close", 0), b = cut_right(&r, dp(46)));
    if (close.hot) draw_rect(b, 0, theme.danger);
    draw_icon(b, "close", 13, close.hot ? 0xFFFFFFFF : active ? theme.text : theme.muted);
    if (close.clicked) window_close();
    for (int i = 0; i < (setup ? 1 : 2); i++) {
        bool max = !setup && i == 0;
        Act a = ui_act(ui_id("window", i + setup), b = cut_right(&r, dp(46)));
        if (a.hot) draw_rect(b, 0, a.held ? theme.press : theme.hover);
        draw_icon(b, max ? (window_is_maximized() ? "restore" : "maximize") : "minimize", 13, active ? theme.text : theme.muted);
        if (a.clicked && max) window_toggle_maximized();
        else if (a.clicked) window_minimize();
    }

    bool on_menu = false;
    for (int i = 0; i < COUNT(menus) && !setup; i++) {
        const char *name = tr(names[i]);
        Rect m = cut_left(&r, text_dp(FONT_REGULAR, TEXT_BODY, name) + dp(16));
        Rect pill = { m.x0, m.y0 + dp(4), m.x1, m.y1 - dp(4) };
        bool open = !strcmp(command_menu_open(), menus[i]), over = ui_over(m);
        on_menu |= over;
        if (over && in.pressed[MOUSE_LEFT]) { if (open) menu_close(); else command_menu(menus[i], pill); }
        else if (over && !open && command_menu_open()[0]) command_menu(menus[i], pill);
        if (open || over) draw_rect(pill, dp(3), open ? theme.press : theme.hover);
        draw_text(m, ALIGN_CENTER, FONT_REGULAR, TEXT_BODY, active ? theme.text : theme.muted, name);
    }

    /* everything else moves the window */
    if (!on_menu && !ui_active() && ui_over(all) && in.pressed[MOUSE_LEFT]) {
        menu_close();
        if (in.clicks == 2 && !setup) window_toggle_maximized();
        else window_begin_move();
    }
}

void titlebar_layout(Rect r, bool setup) { ui_view(VIEW, r, view, setup ? &is_setup : NULL); }
