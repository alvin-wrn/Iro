/* The first window: which language and theme to install. It is in Spanish when
   Windows is, and otherwise in English; choosing another changes it at once. */
#include "app/app.h"
#include "app/config.h"
#include "core/str.h"
#include "i18n/lang.h"
#include "ui/widgets.h"

#define VIEW 0x5E70u

static Scroll scroll[2];
static char chosen[2][48];
static bool installing;
static const AddonType types[2] = { ADDON_LANGUAGE, ADDON_THEME };

void setup_start(void)
{
    const char *code = lang_of_system();
    Addon a = { .type = ADDON_LANGUAGE, .builtin = true };
    str_copy(a.id, sizeof a.id, code);
    str_copy(a.locale, sizeof a.locale, code);
    app_use(&a);
    str_copy(chosen[0], sizeof chosen[0], code);
    str_copy(chosen[1], sizeof chosen[1], "iro-dark");
}

/* What cannot be shown yet, because it is not here, is seen once installed. */
static void choose(int k, const Addon *a)
{
    str_copy(chosen[k], sizeof chosen[k], a->id);
    if (addon_usable(a)) app_use(a);
}

static void preview(Rect r, const Addon *a)
{
    draw_rect(r, dp(3), a->preview[0]);
    Rect p = rect_inset(r, dp(5)), side = cut_right(&p, floorf(rect_w(p) * .36f));
    cut_right(&p, dp(3));
    draw_rect(p, dp(3), a->preview[1]);
    draw_rect(side, dp(3), a->preview[1]);
    side = rect_inset(side, dp(4));
    draw_rect(cut_top(&side, dp(5)), dp(2), a->preview[3]);
    cut_top(&side, dp(3));
    draw_rect(cut_top(&side, dp(5)), dp(2), a->preview[2]);
}

static void column(int k, Rect r)
{
    draw_text(cut_top(&r, dp(24)), ALIGN_LEFT, FONT_STRONG, TEXT_BODY, theme.text, tr(k ? "setup.theme" : "setup.language"));
    cut_top(&r, dp(8));
    u32 sid = ui_id("list", k);
    Rect c = scroll_begin(sid, r, &scroll[k]);
    float top = c.y0;
    for (int i = 0; i < addons_count(); i++) {
        const Addon *a = addons_at(i);
        if (a->type != types[k]) continue;
        const char *detail = a->error ? tr(a->error) : a->busy ? tr("addon.installing") : addon_usable(a) ? addon_about(a) : tr("setup.download");
        Rect row = cut_top(&c, dp(42));
        if (choice_row(ui_id(a->id, k), row, a->name, detail, !strcmp(chosen[k], a->id)) && !installing) choose(k, a);
        if (k) preview((Rect){ row.x1 - dp(74), row.y0 + dp(5), row.x1 - dp(6), row.y1 - dp(5) }, a);
        cut_top(&c, dp(3));
    }
    scroll_end(sid, r, &scroll[k], c.y0 - top);
}

/* Both downloads run at once; it is over when nothing is on its way. */
static void advance(void)
{
    bool waiting = false, failed = false;
    for (int k = 0; k < 2; k++) {
        const Addon *a = addons_find(types[k], chosen[k]);
        if (!a) continue;
        waiting |= a->busy;
        failed |= !addon_usable(a) && !a->busy;
    }
    if (waiting) return;
    installing = false;
    if (failed) { ui_dirty_all(); return; }     /* the row says why; another can be chosen */
    for (int k = 0; k < 2; k++) {
        const Addon *a = addons_find(types[k], chosen[k]);
        if (a) app_use(a);
    }
    setup_done();
}

static void view(Rect r, void *user)
{
    (void)user;
    draw_rect(r, 0, theme.window);
    Rect c = { r.x0 + dp(34), r.y0 + dp(6), r.x1 - dp(34), r.y1 - dp(26) };
    Rect head = cut_top(&c, dp(78));
    draw_icon(cut_left(&head, dp(66)), "logo", 50, theme.accent);
    cut_left(&head, dp(14));
    draw_text((Rect){ head.x0, head.y0 + dp(12), head.x1, head.y0 + dp(42) }, ALIGN_LEFT, FONT_STRONG, TEXT_TITLE, theme.text, tr("setup.title"));
    draw_text((Rect){ head.x0, head.y0 + dp(42), head.x1, head.y0 + dp(64) }, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.muted, tr("setup.text"));
    cut_top(&c, dp(18));

    Rect foot = cut_bottom(&c, dp(30));
    const char *go = tr(installing ? "addon.installing" : "setup.start");
    if (button(ui_id("go", 0), cut_right(&foot, button_width(go) + dp(12)), go, BUTTON_PRIMARY, !installing)) {
        installing = true;
        for (int k = 0; k < 2; k++) {
            Addon *a = addons_find(types[k], chosen[k]);
            if (a && a->listed && !a->installed[0]) addons_install(a);
        }
    }
    CatalogState s = addons_catalog();
    if (s == CATALOG_FAILED) {
        const char *again = tr("addon.retry");
        if (button(ui_id("retry", 0), cut_left(&foot, button_width(again)), again, BUTTON_PLAIN, true)) addons_refresh();
        cut_left(&foot, dp(12));
    }
    if (s != CATALOG_READY) draw_text(foot, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(s == CATALOG_FAILED ? "setup.offline" : "addon.catalog.waiting"));
    cut_bottom(&c, dp(20));

    float half = floorf((rect_w(c) - dp(20)) / 2);
    column(0, cut_left(&c, half));
    cut_left(&c, dp(20));
    column(1, c);
    if (installing) advance();
}

void setup_layout(Rect r) { ui_view(VIEW, r, view, NULL); }
