#include "app/app.h"
#include "app/bring.h"
#include "app/commands.h"
#include "app/config.h"
#include "app/files.h"
#include "app/library.h"
#include "canvas/view.h"
#include "core/str.h"
#include "doc/paint.h"
#include "dock/dock.h"
#include "ext/ext.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "media/fonts.h"
#include "panels/panel.h"
#include "script/session.h"
#include "platform/clock.h"
#include "platform/http.h"
#include "platform/sampler.h"
#include "tools/tool.h"
#include "ui/dialog.h"
#include "ui/menu.h"
#include "ui/ui.h"
#include "ui/widgets.h"
#include "window/window.h"

#define SETUP_W 760
#define SETUP_H 640

static bool setup, running;

/* ---- what is on the window ---- */

static void layout(void)
{
    Rect r = ui_window(), title = cut_top(&r, dp(TITLE_H));
    menu_set_passthrough(title);
    if (setup) {
        setup_layout(r);
        titlebar_layout(title, true);
        return;
    }
    Rect status = cut_bottom(&r, dp(STATUS_H));
    r = (Rect){ r.x0 + dp(3), r.y0, r.x1 - dp(3), r.y1 };
    if (!project_current()) { tool_rest(); home_layout(r); }
    else {
        dock_layout(r);
        if (dock_empty()) welcome_layout(r);
    }
    titlebar_layout(title, false);
    statusbar_layout(status);
    if (project_current()) dock_overlay();
    dialog_layout();
    menu_layout();
}

/* ---- languages and themes ---- */

bool app_uses(const Addon *a)
{
    return !strcmp(a->id, a->type == ADDON_THEME ? config.theme : config.language);
}

static bool put(const Addon *a)
{
    size_t n;
    char *text = addon_read(a, &n);
    if (!text) return false;
    bool ok = a->type == ADDON_THEME ? theme_load(text, n) : lang_load(a->locale[0] ? a->locale : a->id, text, n);
    mem_free(text);
    if (ok) ui_dirty_all();
    return ok;
}

void app_use(const Addon *a)
{
    if (!put(a)) return;
    if (a->type == ADDON_THEME) str_copy(config.theme, sizeof config.theme, a->id);
    else str_copy(config.language, sizeof config.language, a->id);
    if (!setup) config_save();
}

/* The chosen language and theme may be on the disk; they are read from there before
   the first frame, so that nothing is seen changing. */
static void restore(void)
{
    static const AddonType types[2] = { ADDON_LANGUAGE, ADDON_THEME };
    for (int i = 0; i < 2; i++) {
        Addon a = { .type = types[i], .builtin = true };
        str_copy(a.id, sizeof a.id, types[i] == ADDON_THEME ? config.theme : config.language);
        str_copy(a.locale, sizeof a.locale, a.id);
        str_copy(a.entry, sizeof a.entry, types[i] == ADDON_THEME ? "theme.json" : "strings.json");
        str_copy(a.installed, sizeof a.installed, "?");
        put(&a);
    }
}

static void addons_changed(void)
{
    ui_dirty_all();
    /* once no extension is on its way, tabs that nobody provides can go */
    bool busy = setup || !addons_scanned() || ext_loading();
    for (int i = 0; i < addons_count(); i++) busy |= addons_at(i)->busy;
    if (!busy) dock_forget_unknown();
}

void setup_done(void)
{
    setup = false;
    config.ready = true;
    window_set_min(720, 480);
    window_resize_centered(1320, 840);
    config.window = window_placement();
    config_save();
    addons_changed();
    ui_redraw_all();
}

/* ---- events ---- */

static void draw_now(void)
{
    ui_redraw_all();
    if (running) ui_frame(true);
}

static void resized(int w, int h)
{
    if (w < 1 || h < 1) return;
    ui_set_size(w, h);
    if (!running) return;
    device_resize(w, h);
    ui_frame(true);                     /* at once: the edge must not run ahead of the content */
}

static void scaled(float s) { ui_set_scale(s); }

static void key(int vk)
{
    ui_key(vk);
    if (setup || ui_typing() || menu_is_open() || dialog_is_open()) return;
    if (vk == VK_SPACE) view_hand(true);
    if (in.alt || in.down[MOUSE_LEFT]) return;
    if (command_key(vk, in.ctrl, in.shift) || (!in.ctrl && !in.shift && tool_key(vk))) ui_key_hit(vk);
}

static void key_up(int vk) { if (vk == VK_SPACE) view_hand(false); }
static void sampled(void) { monitor_sampled(); dock_dirty("monitor"); }

/* Only pixels: what shows them. Anything else may be anywhere. */
static void painted(bool structure)
{
    static const char *const seen[] = { "canvas", "layers", "canvases" };
    files_project_came();
    if (structure) ui_dirty_all();
    else for (int i = 0; i < COUNT(seen); i++) dock_dirty(seen[i]);
}

static void refused(const char *why) { notice_say(tr(why), true); }

static bool closing(void)
{
    if (setup) return true;             /* not answered: it will be asked again */
    if (!files_can_quit()) return false;
    config.window = window_placement();
    config_save();
    tool_brushes_keep();
    return true;
}

static void dropped(const char *paths, float x, float y) { if (!setup) bring_files(paths, x, y); }

static const WindowEvents events = {
    .resized = resized, .scaled = scaled, .key = key, .key_up = key_up,
    .surroundings = device_surroundings_changed, .tick = jobs_drain_ui, .closing = closing, .dropped = dropped,
};

/* ---- the loop ---- */

/* Sleeps until something happens; draws no more often than the screen shows. */
static void loop(void)
{
    double last = 0;
    bool watching = false;
    double wait = 0;
    while (window_pump(wait)) {
        bool hidden = window_is_minimized(), watch = !hidden && !setup && dock_is_visible("monitor");
        if (watch != watching) sampler_watch(watching = watch);
        if (hidden) { wait = -1; continue; }
        double now = clock_now(), next = ui_next_event(), frame = 1.0 / window_refresh_rate();
        bool due = ui_pending() || (next >= 0 && next <= 0);
        double awake = device_keep_awake(now - window_last_input() < 120);
        if (awake >= 0 && (next < 0 || awake < next)) next = awake;
        if (!due) { wait = next; continue; }
        if (now - last < frame * .9) { wait = fmax(frame - (now - last), 1e-4); continue; }
        last = now;
        ui_frame(true);
        next = ui_next_event();
        if (awake >= 0 && (next < 0 || awake < next)) next = awake;
        wait = ui_pending() ? 1e-4 : next;
    }
}

static void nobody(void) { }

int app_export(const char *data, const char *project, const char *const *set, int n, const char *out)
{
    ScriptError e = { 0 };
    char why[256];
    config_load(data);
    restore();
    jobs_start(nobody);
    thread_register_current("Interface");
    const char *bad = session_export(project, set, n, out, &e);
    jobs_stop();
    fonts_stop();
    if (!bad) return 0;
    if (bad == e.why) session_why(&e, why, sizeof why); else str_copy(why, sizeof why, tr(bad));
    fprintf(stderr, "%s\n", why);
    return 1;
}

int app_run(const char *data, const char *project)
{
    config_load(data);
    library_load();
    addons_set_folder(config_addons());
    setup = !config.ready;
    tools_register();
    edit_gesture = field_gesture;
    panel_canvas_register();
    panel_layers_register();
    panel_canvases_register();
    panel_guides_register();
    panel_relations_register();
    panel_letters_register();
    panel_analysis_register();
    panel_resources_register();
    panel_tools_register();
    panel_color_register();
    panel_tool_options_register();
    panel_monitor_register();
    panel_console_register();
    panel_formulas_register();
    panel_settings_register();
    panel_addons_register();
    commands_register();
    if (setup) setup_start(); else { restore(); config_apply_layout(); }

    ui_init(layout, 1);
    HWND w = window_create(&events, setup ? (Placement){ 0, 0, SETUP_W, SETUP_H, false } : config.window, setup ? SETUP_W : 720, setup ? SETUP_H : 480);
    ui_set_scale(window_scale());
    jobs_start(window_wake);
    thread_register_current("Interface");
    session_start();
    paint_start(&(PaintEvents){ painted, refused });
    sampler_start(sampled);
    device_start(w, config.render, draw_now);
    running = true;
    ui_frame(true);
    window_show(!setup && config.window.maximized);
    addons_start(addons_changed);
    if (project) files_open(project);
    loop();

    running = false;
    http_cancel_all();
    ext_unload_all();
    sampler_stop();
    paint_stop();
    session_end();
    jobs_stop();
    fonts_stop();
    device_stop();
    return 0;
}
