/* Settings: who draws, the language and the theme. */
#include "app/app.h"
#include "app/config.h"
#include "dock/dock.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "render/device.h"
#include "ui/widgets.h"

static Scroll scroll;

static void title(Rect *c, const char *key)
{
    draw_text(cut_top(c, dp(18)), ALIGN_LEFT, FONT_STRONG, TEXT_BODY, theme.text, tr(key));
    cut_top(c, dp(4));
}

static void drawing(Rect *c)
{
    static const char *const names[] = { "render.auto", "render.dedicated", "render.integrated", "render.cpu" };
    static const char *const why[] = { "why.chosen", "why.plugged", "why.battery", "why.saver", "why.remote", "why.only", "why.nogpu", "why.failed", "why.starting", "why.screen" };
    title(c, "settings.render");
    for (int i = 0; i < MODE_COUNT; i++) {
        const Adapter *a = i == MODE_DEDICATED || i == MODE_INTEGRATED ? adapters_get(device_adapters(), i == MODE_DEDICATED) : NULL;
        char now[160];
        const char *detail = a ? a->name : i == MODE_CPU ? tr("render.cpu.detail") : tr("render.none");
        if (i == MODE_AUTO) {
            snprintf(now, sizeof now, "%s: %s (%s)", tr("render.now"), tr(names[device_active()]), tr(why[device_why()]));
            detail = device_mode() == MODE_AUTO ? now : tr("render.auto.detail");
        }
        Rect row = cut_top(c, dp(36));
        bool can = device_available((RenderMode)i);
        if (choice_row(ui_id("render", i), row, tr(names[i]), detail, device_mode() == (RenderMode)i) && can) {
            device_set_mode((RenderMode)i);
            config.render = (RenderMode)i;
            config_save();
        }
        if (!can) draw_rect(row, dp(3), color_alpha(theme.surface, .55f));      /* this device does not have it */
        cut_top(c, dp(2));
    }
}

static void choices(Rect *c, AddonType type, const char *key)
{
    title(c, key);
    for (int i = 0; i < addons_count(); i++) {
        const Addon *a = addons_at(i);
        if (a->type != type || !addon_usable(a)) continue;
        if (choice_row(ui_id(a->id, (int)type), cut_top(c, dp(36)), a->name, addon_about(a), app_uses(a))) app_use(a);
        cut_top(c, dp(2));
    }
}

static void draw(Rect r, void *user)
{
    (void)user;
    r = rect_inset(r, dp(12));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0;
    c.x1 = fmin2(c.x1, c.x0 + dp(480));
    drawing(&c);
    cut_top(&c, dp(16));
    choices(&c, ADDON_LANGUAGE, "setup.language");
    cut_top(&c, dp(16));
    choices(&c, ADDON_THEME, "setup.theme");
    cut_top(&c, dp(12));
    const char *more = tr("settings.more");
    if (button(ui_id("more", 0), cut_left(&(Rect){ c.x0, c.y0, c.x1, c.y0 + dp(BUTTON_H) }, button_width(more)), more, BUTTON_PLAIN, true)) dock_open("addons");
    cut_top(&c, dp(BUTTON_H + 4));
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}

void panel_settings_register(void)
{
    panel_add(&(Panel){ .id = "settings", .title = "panel.settings", .icon = "settings", .home = HOME_CENTER, .size = 480, .draw = draw });
}
