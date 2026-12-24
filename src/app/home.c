/* What there is when no project is open: the ones used lately, the favourite
   templates, and the panels that can do without a project. */
#include "app/app.h"
#include "app/commands.h"
#include "app/files.h"
#include "app/library.h"
#include "app/templates.h"
#include "core/str.h"
#include "dock/dock.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "platform/shell.h"
#include "platform/win.h"
#include "render/render.h"
#include "ui/menu.h"
#include "ui/widgets.h"

#define BACK 0x40E0u
#define SIDE 0x40E1u
#define MAIN 0x40E2u

static Scroll scroll, side_scroll;
static char search[96], chosen[1024];

/* ---- the left side ---- */

static bool entry(u32 id, Rect r, const char *icon, const char *label, bool on)
{
    Act a = ui_act(id, r);
    if (on || a.hot) draw_rect(r, dp(3), on ? theme.press : theme.raised);
    draw_icon(cut_left(&r, dp(30)), icon, 15, on ? theme.accent : theme.muted);
    draw_text(r, ALIGN_LEFT, on ? FONT_STRONG : FONT_REGULAR, TEXT_BODY, on ? theme.accent : theme.text, label);
    return a.clicked;
}

void template_shape(Rect r, double w, double h, u32 color)
{
    double k = fmin(rect_w(r) / w, rect_h(r) / h);
    float pw = fmax2(dp(2), (float)(w * k)), ph = fmax2(dp(2), (float)(h * k));
    draw_rect(rect_round(rect((r.x0 + r.x1 - pw) / 2, (r.y0 + r.y1 - ph) / 2, pw, ph)), dp(1), color);
}

static void templates(Rect r)
{
    int n = 0;
    for (int i = 0; i < template_count(); i++) n += template_in(template_at(i), GROUP_FAVORITES);
    draw_text(cut_top(&r, dp(24)), ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, theme.muted, tr("templates.favorites"));
    if (!n) { draw_paragraph(r, TEXT_SMALL, theme.muted, tr("templates.favorites.none"), true); return; }
    Rect c = scroll_begin(ui_id("templates", 0), r, &side_scroll);
    float top = c.y0;
    for (int i = 0; i < template_count(); i++) {
        const Template *t = template_at(i);
        if (!template_in(t, GROUP_FAVORITES)) continue;
        Rect row = cut_top(&c, dp(34));
        cut_top(&c, dp(1));
        Act a = ui_act(ui_id("template", i), row);
        if (a.hot) draw_rect(row, dp(3), theme.raised);
        template_shape(rect_inset(cut_left(&row, dp(34)), dp(7)), t->w * t->aspect, t->h, theme.muted);
        char s[96];
        template_about(t, s, sizeof s);
        draw_text((Rect){ row.x0, row.y0 + dp(2), row.x1, row.y0 + dp(18) }, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, tr(t->name));
        draw_text((Rect){ row.x0, row.y0 + dp(17), row.x1, row.y1 - dp(1) }, ALIGN_LEFT, FONT_REGULAR, 10, theme.muted, s);
        if (a.clicked) project_dialog_from(t->id);
    }
    scroll_end(ui_id("templates", 0), r, &side_scroll, c.y0 - top);
}

static void side(Rect r, void *user)
{
    (void)user;
    draw_rect(r, dp(4), theme.surface);
    r = rect_inset(r, dp(12));
    if (button(ui_id("new", 0), cut_top(&r, dp(30)), tr("project.new"), BUTTON_PRIMARY, true)) command_run("file.new");
    cut_top(&r, dp(6));
    if (button(ui_id("open", 0), cut_top(&r, dp(30)), tr("project.open"), BUTTON_PLAIN, true)) command_run("file.open");
    cut_top(&r, dp(14));
    const char *alone = dock_alone();
    if (entry(ui_id("projects", 0), cut_top(&r, dp(28)), "project", tr("home.projects"), !alone[0])) dock_set_alone("");
    for (int i = 0; i < panel_count(); i++) {
        const Panel *p = panel_at(i);
        if (p->works) continue;
        cut_top(&r, dp(1));
        if (entry(ui_id(p->id, 1), cut_top(&r, dp(28)), p->icon, tr(p->title), !strcmp(alone, p->id))) dock_set_alone(p->id);
    }
    cut_top(&r, dp(14));
    templates(r);
}

/* ---- the projects ---- */

static void when(i64 t, char *out, size_t cap)
{
    FILETIME f;
    SYSTEMTIME u, l;
    u64 v = ((u64)t + 11644473600ull) * 10000000ull;
    f.dwLowDateTime = (DWORD)v;
    f.dwHighDateTime = (DWORD)(v >> 32);
    wchar_t day[80], hour[40], *code = utf8_to_wide(lang_code());
    *out = 0;
    if (t > 0 && FileTimeToSystemTime(&f, &u) && SystemTimeToTzSpecificLocalTime(NULL, &u, &l)
        && GetDateFormatEx(code, DATE_SHORTDATE, &l, NULL, day, 80, NULL) && GetTimeFormatEx(code, TIME_NOSECONDS, &l, NULL, hour, 40)) {
        char *d = wide_to_utf8(day), *h = wide_to_utf8(hour);
        snprintf(out, cap, "%s  %s", d, h);
        mem_free(d);
        mem_free(h);
    }
    mem_free(code);
}

static const char *file_name(const char *path) { const char *s = strrchr(path, '\\'); return s ? s + 1 : path; }

static int which(void)
{
    for (int i = 0; i < library_count(); i++) if (!strcmp(library_at(i)->path, chosen)) return i;
    return -1;
}

static void open_it(void *u) { (void)u; if (which() >= 0) files_open(chosen); }
static void show_it(void *u) { (void)u; if (which() >= 0) shell_show(chosen); }
static void forget_it(void *u) { (void)u; if (which() >= 0) library_forget(which()); }

static void menu(const Recent *r)
{
    MenuItem m[3] = { { .icon = "open", .run = open_it, .disabled = r->state == LOOK_MISSING }, { .icon = "folder", .run = show_it, .disabled = r->state == LOOK_MISSING }, { .icon = "close", .group = 1, .run = forget_it } };
    static const char *const names[] = { "project.open", "home.show", "home.forget" };
    for (int i = 0; i < 3; i++) str_copy(m[i].label, sizeof m[i].label, tr(names[i]));
    str_copy(chosen, sizeof chosen, r->path);
    menu_open(m, 3, (Rect){ in.x, in.y, in.x, in.y });
}

static void picture(Rect box, const Recent *r)
{
    if (!r->tex || !texture_get(r->tex)) {
        if (r->state == LOOK_READY) template_shape(rect_inset(box, dp(6)), r->peek.w * r->peek.aspect, r->peek.h, theme.press);
        else if (r->state == LOOK_MISSING) draw_icon(box, "missing", 20, theme.muted);
        return;
    }
    float k = fmin2(1.5f, fmin2(rect_w(box) / (float)r->peek.pw, rect_h(box) / (float)r->peek.ph)), w = fmax2(2, floorf((float)r->peek.pw * k)), h = fmax2(2, floorf((float)r->peek.ph * k));
    Rect p = rect(floorf((box.x0 + box.x1 - w) / 2), floorf((box.y0 + box.y1 - h) / 2), w, h);
    draw_checker(p, dp(5));
    draw_image(p, (Rect){ 0, 0, 1, 1 }, r->tex, r->rev, false);
}

static void card(Rect r, Recent *p, int i, bool as_list)
{
    library_look(p);
    Act a = ui_act(ui_id("card", i), r);
    draw_rect(r, dp(4), a.held ? theme.press : a.hot ? theme.hover : theme.raised);
    if (a.hot) ui_tip(ui_id("card", i), r, p->path);
    char name[128], detail[200], date[96], mode[24];
    str_copy(name, sizeof name, p->peek.name[0] ? p->peek.name : file_name(p->path));
    when(p->when, date, sizeof date);
    snprintf(mode, sizeof mode, "mode.%s", color_mode_ids[p->peek.mode]);
    if (p->state == LOOK_MISSING) str_copy(detail, sizeof detail, tr("home.missing"));
    else if (p->state == LOOK_READY) snprintf(detail, sizeof detail, "%d \xC3\x97 %d px  \xC2\xB7  %s", p->peek.w, p->peek.h, tr(mode));
    else detail[0] = 0;
    u32 fg = p->state == LOOK_MISSING ? theme.muted : theme.text;
    if (as_list) {
        r = rect_inset(r, dp(6));
        picture(cut_left(&r, dp(64)), p);
        cut_left(&r, dp(10));
        float cy = floorf((r.y0 + r.y1) / 2);
        draw_text(cut_right(&r, dp(120)), ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, theme.muted, date);
        draw_text((Rect){ r.x1 - dp(190), r.y0, r.x1 - dp(10), r.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, detail);
        r.x1 -= dp(200);
        draw_text((Rect){ r.x0, cy - dp(16), r.x1, cy }, ALIGN_LEFT, FONT_STRONG, TEXT_BODY, fg, name);
        draw_text((Rect){ r.x0, cy, r.x1, cy + dp(15) }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, p->path);
    } else {
        r = rect_inset(r, dp(8));
        Rect text = cut_bottom(&r, dp(48));
        picture(r, p);
        cut_top(&text, dp(4));
        draw_text(cut_top(&text, dp(16)), ALIGN_LEFT, FONT_STRONG, TEXT_BODY, fg, name);
        draw_text(cut_top(&text, dp(14)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, detail);
        draw_text(cut_top(&text, dp(14)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, date);
    }
    if (a.clicked) { if (p->state == LOOK_MISSING) notice_say(tr("home.missing"), true); else files_open(p->path); }
    if (a.menu) menu(p);
}

static bool found(const Recent *r)
{
    char a[1200], b[96];
    snprintf(a, sizeof a, "%s %s", r->path, r->peek.name);
    str_copy(b, sizeof b, search);
    wchar_t *x = utf8_to_wide(a), *y = utf8_to_wide(b);
    CharLowerW(x);
    CharLowerW(y);
    bool ok = wcsstr(x, y) != NULL;
    mem_free(x);
    mem_free(y);
    return ok;
}

static void projects(Rect r)
{
    Rect head = cut_top(&r, dp(26));
    bool list = library_prefs.projects_list;
    if (icon_button(ui_id("list", 0), cut_right(&head, dp(26)), "list", tr("view.list"), list)) list = true;
    if (icon_button(ui_id("grid", 0), cut_right(&head, dp(26)), "tiles", tr("view.tiles"), !list)) list = false;
    if (list != library_prefs.projects_list) { library_prefs.projects_list = list; scroll.y = 0; library_save(); }
    cut_right(&head, dp(8));
    if (search_field(ui_id("search", 0), cut_right(&head, fmin2(dp(260), rect_w(head) / 2)), search, sizeof search, tr("home.search"))) scroll.y = 0;
    draw_text(head, ALIGN_LEFT, FONT_STRONG, 15, theme.text, tr("home.recent"));
    cut_top(&r, dp(12));
    if (!library_count()) {
        float cy = floorf((r.y0 + r.y1) / 2);
        draw_icon((Rect){ r.x0, cy - dp(56), r.x1, cy - dp(16) }, "project", 34, theme.press);
        draw_text((Rect){ r.x0, cy - dp(8), r.x1, cy + dp(12) }, ALIGN_CENTER, FONT_REGULAR, TEXT_BODY, theme.muted, tr("home.none"));
        return;
    }
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0, gap = dp(8);
    int cols = list ? 1 : imax(1, (int)((rect_w(c) + gap) / (dp(196) + gap))), n = 0;
    float w = (rect_w(c) - gap * (float)(cols - 1)) / (float)cols, h = list ? dp(52) : dp(188), step = h + (list ? dp(2) : gap);
    for (int i = 0; i < library_count(); i++) {
        Recent *p = library_at(i);
        if (search[0] && !found(p)) continue;
        Rect box = rect_round(rect(c.x0 + (float)(n % cols) * (w + gap), top + (float)(n / cols) * step, w, h));
        n++;
        if (!rect_empty(rect_and(box, view))) card(box, p, i, list);        /* only these are read from the disk */
    }
    if (!n) draw_text(cut_top(&c, dp(40)), ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.muted, tr("search.none"));
    scroll_end(ui_id("scroll", 0), view, &scroll, (float)((n + cols - 1) / cols) * step);
}

static void main_view(Rect r, void *user)
{
    (void)user;
    const Panel *p = panel_find(dock_alone());
    draw_rect(r, dp(4), theme.surface);
    clip_push(r);
    if (p) p->draw(r, p->user); else projects(rect_inset(r, dp(16)));
    clip_pop();
}

static void back(Rect r, void *user) { (void)user; draw_rect(r, 0, theme.window); }

void home_layout(Rect r)
{
    dock_rest(MAIN);
    ui_view(BACK, rect_inset(r, -dp(3)), back, NULL);
    ui_view(SIDE, cut_left(&r, dp(210)), side, NULL);
    cut_left(&r, dp(3));
    ui_view(MAIN, r, main_view, NULL);
}