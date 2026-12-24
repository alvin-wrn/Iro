/* Add-ons: finding, installing, updating, turning off and removing them. */
#include "app/app.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "ui/widgets.h"

#define ROW 48.f

static Scroll scroll;
static int shown = ADDON_EXTENSION;

static void picture(Rect r, const Addon *a)
{
    if (a->type != ADDON_THEME) {
        draw_rect(r, dp(4), theme.press);
        draw_icon(r, a->icon[0] ? a->icon : a->type == ADDON_LANGUAGE ? "language" : "puzzle", 16, theme.accent);
        return;
    }
    draw_rect(r, dp(4), a->preview[0]);
    Rect in_ = rect_inset(r, dp(6));
    float h = floorf(rect_h(in_) / 3);
    for (int i = 0; i < 3; i++) draw_rect(rect_inset(cut_top(&in_, h), dp(1)), dp(2), a->preview[i == 0 ? 3 : i == 1 ? 4 : 2]);
}

static void entry(Rect r, Addon *a)
{
    draw_rect(r, dp(4), theme.raised);
    r = rect_inset(r, dp(7));
    float cy = floorf((r.y0 + r.y1) / 2);
    Rect pic = cut_left(&r, dp(34));
    picture(pic, a);
    cut_left(&r, dp(12));

    /* buttons, from the right */
    const char *label = NULL;
    int what = 0;
    if (a->busy) label = tr("addon.installing");
    else if (addon_has_update(a)) { label = tr("addon.update"); what = 1; }
    else if (a->listed && !addon_usable(a)) { label = tr("addon.install"); what = 1; }
    else if (addon_usable(a) && a->type != ADDON_EXTENSION && !app_uses(a)) { label = tr("addon.use"); what = 2; }
    if (label) {
        float w = button_width(label);
        Rect b = cut_right(&r, w);
        if (button(ui_id(a->id, 1 + (int)a->type * 8), rect(b.x0, cy - dp(12), w, dp(24)), label, what == 1 ? BUTTON_PRIMARY : BUTTON_PLAIN, what != 0)) {
            if (what == 1) addons_install(a); else app_use(a);
        }
        cut_right(&r, dp(8));
    }
    if (a->installed[0] && !a->busy) {
        if (a->type == ADDON_EXTENSION) {
            bool on = a->enabled;
            Rect t = cut_right(&r, dp(34));
            if (toggle(ui_id(a->id, 2), (Rect){ t.x0, cy - dp(16), t.x1, cy + dp(16) }, "", &on)) addons_enable(a, on);
            cut_right(&r, dp(8));
        }
        bool in_use = a->type != ADDON_EXTENSION && app_uses(a);
        if (!in_use) {
            Rect t = cut_right(&r, dp(26));
            if (icon_button(ui_id(a->id, 3 + (int)a->type * 8), rect(t.x0, cy - dp(13), dp(26), dp(26)), "trash", tr("addon.remove"), false)) { addons_remove(a); return; }
            cut_right(&r, dp(4));
        }
    }

    char s[160];
    snprintf(s, sizeof s, "%s%s%s", a->installed[0] ? a->installed : a->version, a->author[0] ? "  \xC2\xB7  " : "", a->author);
    float w = draw_text((Rect){ r.x0, r.y0, r.x1, r.y0 + dp(17) }, ALIGN_LEFT, FONT_STRONG, TEXT_BODY, theme.text, a->name);
    draw_text((Rect){ r.x0 + w + dp(10), r.y0, r.x1, r.y0 + dp(17) }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
    draw_text((Rect){ r.x0, r.y0 + dp(17), r.x1, r.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, a->error ? theme.danger : theme.muted, a->error ? tr(a->error) : addon_about(a));
}

static void draw(Rect r, void *user)
{
    (void)user;
    r = rect_inset(r, dp(12));
    const char *names[] = { tr("addons.languages"), tr("addons.themes"), tr("addons.extensions") };
    Rect head = cut_top(&r, dp(BUTTON_H));
    if (icon_button(ui_id("refresh", 0), cut_right(&head, dp(BUTTON_H)), "refresh", tr("addon.refresh"), false)) addons_refresh();
    cut_right(&head, dp(8));
    if (segments(ui_id("type", 0), head, names, 3, &shown, 0)) scroll.y = 0;
    cut_top(&r, dp(8));
    CatalogState s = addons_catalog();
    if (s != CATALOG_READY) {
        draw_text(cut_top(&r, dp(20)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(s == CATALOG_FAILED ? "addon.catalog.failed" : "addon.catalog.waiting"));
        cut_top(&r, dp(6));
    }
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0;
    int n = 0;
    for (int i = 0; i < addons_count(); i++) {
        if ((int)addons_at(i)->type != shown) continue;
        Rect row = cut_top(&c, dp(ROW));
        /* those out of view are not even laid out */
        if (!rect_empty(rect_and(row, view))) entry(row, addons_at(i));
        cut_top(&c, dp(2));
        n++;
    }
    if (!n && s == CATALOG_READY) draw_text(cut_top(&c, dp(40)), ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.muted, tr("addon.none"));
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}

void panel_addons_register(void)
{
    panel_add(&(Panel){ .id = "addons", .title = "panel.addons", .icon = "puzzle", .home = HOME_CENTER, .size = 480, .draw = draw });
}
