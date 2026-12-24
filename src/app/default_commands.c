/* The commands of Iro itself. */
#include "app/app.h"
#include "app/commands.h"
#include "doc/paint.h"
#include "dock/dock.h"
#include "panels/canvas.h"
#include "panels/panel.h"
#include "platform/win.h"
#include "tools/color.h"
#include "window/window.h"

static void new_canvas(void *u) { (void)u; new_dialog_open(); }
static void close_canvas(void *u) { (void)u; paint_open(NULL); }
static void quit(void *u) { (void)u; window_close(); }
static void undo(void *u) { (void)u; paint_undo(); }
static void redo(void *u) { (void)u; paint_redo(); }
static void zoom_in(void *u) { (void)u; canvas_zoom_center(1.5f); }
static void zoom_out(void *u) { (void)u; canvas_zoom_center(1 / 1.5f); }
static void fit(void *u) { (void)u; canvas_fit(); }
static void actual(void *u) { (void)u; canvas_actual_size(); }
static void toggle_panel(void *id) { dock_toggle(id); }
static void reset(void *u) { (void)u; dock_default(); }
static void swap(void *u) { (void)u; color_swap(); }
static void open_settings(void *u) { (void)u; dock_open("settings"); }
static void close_tab(void *u) { (void)u; dock_close(dock_context()); }
static void float_tab(void *u) { (void)u; dock_float(dock_context()); }

static bool has_canvas(void *u) { (void)u; return doc_current() != NULL; }
static bool can_undo(void *u) { (void)u; return paint_can_undo(); }
static bool can_redo(void *u) { (void)u; return paint_can_redo(); }
static bool panel_open(void *id) { return dock_is_open(id); }
static bool tab_floats(void *u) { (void)u; return dock_is_floating(dock_context()); }

void commands_register(void)
{
    static const Command all[] = {
        { .id = "file.new", .label = "file.new", .icon = "new", .menu = "file", .group = 0, .key = 'N', .ctrl = true, .run = new_canvas },
        { .id = "file.close", .label = "file.close", .icon = "close", .menu = "file", .group = 0, .key = 'W', .ctrl = true, .run = close_canvas, .enabled = has_canvas },
        { .id = "file.settings", .label = "panel.settings", .icon = "settings", .menu = "file", .group = 1, .key = VK_OEM_COMMA, .ctrl = true, .run = open_settings },
        { .id = "file.quit", .label = "file.quit", .icon = "exit", .menu = "file", .group = 2, .key = 'Q', .ctrl = true, .run = quit },
        { .id = "edit.undo", .label = "edit.undo", .icon = "undo", .menu = "edit canvas", .group = 0, .key = 'Z', .ctrl = true, .run = undo, .enabled = can_undo },
        { .id = "edit.redo", .label = "edit.redo", .icon = "redo", .menu = "edit canvas", .group = 0, .key = 'Z', .ctrl = true, .shift = true, .run = redo, .enabled = can_redo },
        { .id = "edit.swap", .label = "color.swap", .icon = "swap", .menu = "edit color", .group = 1, .key = 'X', .run = swap },
        { .id = "view.in", .label = "view.in", .icon = "zoom-in", .menu = "view", .group = 0, .key = VK_OEM_PLUS, .ctrl = true, .run = zoom_in, .enabled = has_canvas },
        { .id = "view.out", .label = "view.out", .icon = "zoom-out", .menu = "view", .group = 0, .key = VK_OEM_MINUS, .ctrl = true, .run = zoom_out, .enabled = has_canvas },
        { .id = "view.fit", .label = "view.fit", .icon = "fit", .menu = "view canvas", .group = 1, .key = '0', .ctrl = true, .run = fit, .enabled = has_canvas },
        { .id = "view.actual", .label = "view.actual", .icon = "actual", .menu = "view canvas", .group = 1, .key = '1', .ctrl = true, .run = actual, .enabled = has_canvas },
        { .id = "window.reset", .label = "window.reset", .icon = "layout", .menu = "window", .group = 1, .run = reset },
        { .id = "tab.float", .label = "tab.float", .icon = "float", .menu = "tab", .group = 0, .run = float_tab, .checked = tab_floats },
        { .id = "tab.close", .label = "tab.close", .icon = "close", .menu = "tab", .group = 1, .run = close_tab },
    };
    for (int i = 0; i < COUNT(all); i++) command_add(&all[i]);
    command_add(&(Command){ .id = "edit.redo2", .label = "edit.redo", .key = 'Y', .ctrl = true, .run = redo, .enabled = can_redo });
    /* one entry for each window; those of extensions come with theirs */
    for (int i = 0; i < panel_count(); i++) command_add_panel(panel_at(i));
}

void command_add_panel(const Panel *p)
{
    Command c = { .menu = "window", .group = 0, .run = toggle_panel, .checked = panel_open, .user = (void *)p->id, .owner = p->owner };
    snprintf(c.id, sizeof c.id, "w:%.60s", p->id);
    snprintf(c.label, sizeof c.label, "%s", p->title);
    snprintf(c.icon, sizeof c.icon, "%s", p->icon);
    command_add(&c);
}
