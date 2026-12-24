/* A new project; and what can be changed of one that is open. */
#include "app/app.h"
#include "app/files.h"
#include "app/library.h"
#include "app/project_page.h"
#include "app/templates.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "platform/file_dialog.h"
#include "tools/color.h"
#include "ui/dialog.h"
#include "ui/list.h"
#include "ui/menu.h"
#include "ui/widgets.h"
#include "window/window.h"

#define LABEL 84.f
#define CM_IN 2.54

static struct {
    bool made, own_aspect;      /* it has values; the pixel is none of the usual */
    char name[96];
    Page page;
    double canvases;
    int mode, print, paper, media, group;
    char preset[64], editing[64];       /* the template chosen, and the one being changed */
    char search[96];
} now = { .page = { .w = 1920, .h = 1080, .dpi = 72, .aspect = 1 }, .canvases = 1, .paper = 1, .media = MEDIA_LINK, .group = GROUP_FIRST };

static Scroll scroll, field_scroll;
static List list;
static char menu_id[64], name_next[64];       /* name_next: its name is to be written, when it is drawn */

static int px(double v) { return iclamp((int)(v * unit_px(now.page.unit, now.page.dpi) + .5), 1, CANVAS_MOST); }

static void use(const Template *t)
{
    Page *g = &now.page;
    str_copy(now.preset, sizeof now.preset, t->id);
    if (t->ratio) {             /* the longer side stays */
        double side = fmax(g->w, g->h);
        g->w = t->w >= t->h ? side : side * t->w / t->h;
        g->h = t->w >= t->h ? side * t->h / t->w : side;
        g->keep = true;
    } else {
        *g = (Page){ .w = t->w, .h = t->h, .unit = t->unit, .dpi = t->dpi, .aspect = t->aspect };
        now.mode = t->mode;
        now.print = t->print;
        now.paper = t->paper;
        now.own_aspect = false;
    }
    g->ratio = g->w / g->h;
}

static void put(Template *t)
{
    t->w = now.page.w;
    t->h = now.page.h;
    t->unit = now.page.unit;
    t->dpi = now.page.dpi;
    t->aspect = now.page.aspect;
    t->mode = now.mode;
    t->print = now.print;
    t->paper = now.paper;
    t->ratio = false;
}

static void touched(void) { now.preset[0] = 0; }

/* ---- making it ---- */

static void create(void)
{
    static const u32 papers[] = { 0, 0xFFFFFFFF, 0xFF000000 };
    char layer[64], name[64];
    int w = px(now.page.w), h = px(now.page.h), n = (int)now.canvases;
    Project *p = project_new(now.name[0] ? now.name : tr("project.untitled"), (ColorMode)now.mode, (Print)now.print, now.page.dpi, now.page.unit);
    p->aspect = now.page.aspect;
    p->media = (Media)now.media;
    snprintf(layer, sizeof layer, "%s 1", tr("layer"));
    for (int i = 0; i < n; i++) {
        snprintf(name, sizeof name, "%s %d", tr("canvas"), i + 1);
        project_add(p, canvas_make(name, w, h, now.paper == 3 ? color_rgb() : papers[now.paper], layer), i);
    }
    p->active = 0;
    files_new(p, library_prefs.folder);
}

static void folder_chosen(const char *path, void *then_create)
{
    if (!path) return;
    str_copy(library_prefs.folder, sizeof library_prefs.folder, path);
    library_save();
    ui_dirty_all();
    if (then_create && dialog_is_open()) { dialog_close(); create(); }
}

static void ask_folder(bool then_create)
{
    static char yes;
    file_ask(&(FileAsk){ .folders = true, .owner = window_handle(), .title = tr("project.folder"), .folder = library_prefs.folder[0] ? library_prefs.folder : NULL, .done = folder_chosen, .user = then_create ? &yes : NULL });
}

static void finish(void)
{
    if (now.media == MEDIA_FOLDER && !library_prefs.folder[0]) { ask_folder(true); return; }     /* it has to be somewhere */
    dialog_close();
    create();
}

/* ---- the templates ---- */

static void groups(Rect r)
{
    for (int i = 0; i < template_groups(); i++) {
        Rect row = cut_top(&r, dp(24));
        cut_top(&r, dp(i == GROUP_FIRST - 1 ? 9 : 1));
        Act a = ui_act(ui_id("group", i), row);
        bool on = now.group == i && !now.search[0];
        if (on || a.hot) draw_rect(row, dp(3), on ? theme.press : theme.raised);
        row.x0 += dp(8);
        draw_text(row, ALIGN_LEFT, on ? FONT_STRONG : FONT_REGULAR, TEXT_BODY, on ? theme.accent : theme.text, tr(template_group_name(i)));
        if (a.clicked) { now.group = i; now.search[0] = 0; scroll.y = 0; ui_dirty_all(); }
    }
}

static void do_create(void *u) { (void)u; Template *t = template_find(menu_id); if (t) { use(t); finish(); } }
static void do_favorite(void *u) { (void)u; Template *t = template_find(menu_id); if (t) { t->favorite = !t->favorite; templates_save(); } ui_dirty_all(); }
static void do_edit(void *u) { (void)u; Template *t = template_find(menu_id); if (t) { use(t); str_copy(now.editing, sizeof now.editing, t->id); } ui_dirty_all(); }
static void do_rename(void *u) { (void)u; Template *t = template_find(menu_id); if (t) str_copy(name_next, sizeof name_next, t->id); ui_dirty_all(); }
static void do_restore(void *u) { (void)u; template_restore(menu_id); ui_dirty_all(); }
static void do_unhide(void *g) { template_unhide((int)(intptr_t)g); ui_dirty_all(); }

static void do_delete(void *u)
{
    (void)u;
    Template *t = template_find(menu_id);
    if (t) { t->hidden = true; templates_save(); }
    if (!strcmp(now.editing, menu_id)) now.editing[0] = 0;
    ui_dirty_all();
}

static void added(const Template *like, bool own_values)
{
    Template copy = *like;
    Template *t = template_add(&copy);
    if (own_values) { put(t); templates_save(); }
    now.group = GROUP_MINE;
    now.search[0] = 0;
    now.editing[0] = 0;
    str_copy(now.preset, sizeof now.preset, t->id);
    scroll.y = 1e6f;                    /* where it is; clamped when it is laid out */
    str_copy(name_next, sizeof name_next, t->id);
    ui_dirty_all();
}

static void do_clone(void *u) { (void)u; const Template *t = template_find(menu_id); if (t) added(t, false); }

/* t: NULL over the empty part. */
static void menu(const Template *t)
{
    MenuItem m[10] = { 0 };
    int n = 0, gone = now.group >= GROUP_MINE ? template_hidden_in(now.group) : 0;
#define ITEM(key, icon_, group_, fn) (str_copy(m[n].label, sizeof m[n].label, tr(key)), str_copy(m[n].icon, sizeof m[n].icon, icon_), m[n].group = group_, m[n].run = fn, n++)
    if (t) {
        str_copy(menu_id, sizeof menu_id, t->id);
        ITEM("template.create", "new", 0, do_create);
        ITEM(t->favorite ? "template.unfavorite" : "template.favorite", t->favorite ? "star-full" : "star", 0, do_favorite);
        if (!t->ratio) ITEM("template.edit", "edit", 1, do_edit);
        ITEM("template.rename", "sliders", 1, do_rename);
        ITEM("template.clone", "copy", 1, do_clone);
        if (t->changed && t->group != GROUP_MINE) ITEM("template.restore", "undo", 2, do_restore);
        ITEM("template.delete", "trash", 2, do_delete);
    }
    if (gone) { ITEM("template.unhide", "eye", 3, do_unhide); m[n - 1].user = (void *)(intptr_t)now.group; }
#undef ITEM
    if (n) menu_open(m, n, (Rect){ in.x, in.y, in.x, in.y });
}

static void card(Rect r, Template *t, bool as_list)
{
    u32 id = str_hash(t->id);
    if (!strcmp(name_next, t->id)) { name_next[0] = 0; list_rename(&list, id, tr(t->name)); }
    bool on = !strcmp(now.preset, t->id);
    Rect star = as_list ? (Rect){ r.x1 - dp(26), r.y0, r.x1, r.y1 } : (Rect){ r.x1 - dp(24), r.y0, r.x1, r.y0 + dp(24) };
    bool over = ui_over(r), on_star = over && rect_has(star, in.x, in.y);
    Act s = { 0 }, a = { 0 };
    if (on_star || ui_active() == ui_id(t->id, 1)) s = ui_act(ui_id(t->id, 1), star);
    if (!on_star) a = ui_act(ui_id(t->id, 0), r);
    if (on_star && in.released[MOUSE_RIGHT]) a.menu = true;
    draw_rect(r, dp(3), on ? theme.press : over ? theme.hover : theme.raised);
    u32 shape = on ? theme.accent : theme.muted;
    char name[64], about[96], detail[160], mode[24];
    str_copy(name, sizeof name, tr(t->name));
    template_about(t, about, sizeof about);
    snprintf(mode, sizeof mode, "mode.%s", color_mode_ids[t->mode]);
    snprintf(detail, sizeof detail, "%s  \xC2\xB7  %g %s  \xC2\xB7  %s", about, t->dpi, tr("dpi"), tr(mode));
    bool named;
    if (as_list) {
        Rect c = r;
        template_shape(rect_inset(cut_left(&c, dp(40)), dp(7)), t->w * t->aspect, t->h, shape);
        c.x1 = star.x0;
        float cy = floorf((r.y0 + r.y1) / 2);
        named = list_name(&list, id, t->ratio ? c : (Rect){ c.x0, cy - dp(16), c.x1, cy }, name, sizeof name, theme.text, false);
        if (!t->ratio) draw_text((Rect){ c.x0, cy, c.x1, cy + dp(14) }, ALIGN_LEFT, FONT_REGULAR, 10, theme.muted, detail);
    } else {
        Rect c = rect_inset(r, dp(6)), text = cut_bottom(&c, dp(32));
        template_shape(rect_inset(c, dp(5)), t->w * t->aspect, t->h, shape);
        Rect line = cut_top(&text, dp(17));
        bool renaming = list.renaming == id;
        named = renaming && list_name(&list, id, line, name, sizeof name, theme.text, false);
        if (!renaming) draw_text(line, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.text, name);
        draw_text(text, ALIGN_CENTER, FONT_REGULAR, 10, theme.muted, about);
        if (over && !on_star) ui_tip(ui_id(t->id, 0), r, t->ratio ? name : detail);
    }
    if (t->favorite || over) draw_icon(star, t->favorite ? "star-full" : "star", 12, t->favorite || on_star ? theme.accent : theme.muted);
    if (on_star) ui_tip(ui_id(t->id, 1), star, tr(t->favorite ? "template.unfavorite" : "template.favorite"));
    if (named && name[0]) { str_copy(t->name, sizeof t->name, name); template_changed(t); }
    if (s.clicked) { t->favorite = !t->favorite; templates_save(); ui_dirty_all(); }
    if (a.pressed && !a.twice) { use(t); now.editing[0] = 0; ui_dirty_all(); }
    if (a.pressed && a.twice && list.renaming != id) finish();
    if (a.menu) menu(t);
}

static void cards(Rect view)
{
    bool as_list = library_prefs.templates_list;
    Rect c = scroll_begin(ui_id("presets", 0), view, &scroll);
    float gap = dp(as_list ? 2 : 4), h = dp(as_list ? 36 : 96), step = h + gap;
    int cols = as_list ? 1 : imax(1, (int)((rect_w(c) + gap) / (dp(108) + gap))), n = 0;
    float w = (rect_w(c) - gap * (float)(cols - 1)) / (float)cols;
    bool on_one = false;
    for (int i = 0; i < template_count() && dialog_is_open(); i++) {
        Template *t = template_at(i);
        if (now.search[0] ? t->hidden || !template_matches(t, now.search) : !template_in(t, now.group)) continue;
        Rect r = rect_round(rect(c.x0 + (float)(n % cols) * (w + gap), c.y0 + (float)(n / cols) * step, w, h));
        n++;
        on_one |= ui_over(r);
        if (!rect_empty(rect_and(r, view))) card(r, t, as_list);
    }
    if (!n) draw_paragraph((Rect){ c.x0 + dp(4), c.y0 + dp(4), c.x1 - dp(4), c.y1 }, TEXT_SMALL, theme.muted, tr(now.search[0] ? "search.none" : now.group == GROUP_FAVORITES ? "templates.favorites.none" : "templates.none"), true);
    if (!on_one && ui_over(view) && in.released[MOUSE_RIGHT] && !ui_active()) menu(NULL);
    scroll_end(ui_id("presets", 0), view, &scroll, (float)((n + cols - 1) / cols) * step);
}

static void templates(Rect r)
{
    Rect head = cut_top(&r, dp(24));
    bool as_list = library_prefs.templates_list;
    if (icon_button(ui_id("list", 0), cut_right(&head, dp(24)), "list", tr("view.list"), as_list)) as_list = true;
    if (icon_button(ui_id("tiles", 0), cut_right(&head, dp(24)), "tiles", tr("view.tiles"), !as_list)) as_list = false;
    if (as_list != library_prefs.templates_list) { library_prefs.templates_list = as_list; scroll.y = 0; library_save(); }
    cut_right(&head, dp(6));
    if (search_field(ui_id("search", 0), head, now.search, sizeof now.search, tr("templates.search"))) scroll.y = 0;
    cut_top(&r, dp(8));
    cards(r);
}

/* ---- the fields ---- */

/* The usual resolutions and what each is for. */
static bool resolution(Rect *c, double *dpi)
{
    static const struct { int v; const char *what; } all[] = {
        { 72, "dpi.screen" }, { 96, "dpi.windows" }, { 144, "dpi.retina" }, { 150, "dpi.draft" }, { 200, "dpi.large" }, { 254, NULL }, { 300, "dpi.print" },
        { 350, "dpi.manga" }, { 400, NULL }, { 600, "dpi.line" }, { 1200, "dpi.film" }, { 2400, NULL } };
    enum { N = COUNT(all) + 1 };
    static char text[N][96];
    const char *names[N], *units[2] = { tr("dpi"), tr("dpcm") };
    bool cm = library_prefs.per_cm, hit = false;
    double v = cm ? *dpi / CM_IN : *dpi;
    int unit = cm, chosen = N - 1;
    Rect r = labelled(c, tr("project.dpi"), LABEL);
    if (dropdown(ui_id("dpi.unit", 0), cut_right(&r, dp(78)), units, 2, NULL, &unit)) { library_prefs.per_cm = unit == 1; library_save(); }
    cut_right(&r, dp(4));
    if (number_field(ui_id("dpi", 0), r, &v, cm ? 1 / CM_IN : 1, cm ? 9600 / CM_IN : 9600, 2, "")) { *dpi = cm ? v * CM_IN : v; hit = true; }
    for (int i = 0; i < COUNT(all); i++) {
        snprintf(text[i], sizeof text[i], "%.4g %s%s%s", cm ? all[i].v / CM_IN : all[i].v, units[cm], all[i].what ? "  \xC2\xB7  " : "", all[i].what ? tr(all[i].what) : "");
        names[i] = text[i];
        if (fabs(*dpi - all[i].v) < .01) chosen = i;
    }
    names[N - 1] = tr("custom");
    if (dropdown(ui_id("dpi.usual", 0), labelled(c, "", LABEL), names, chosen == N - 1 ? N : N - 1, NULL, &chosen) && chosen < N - 1) { *dpi = all[chosen].v; hit = true; }
    return hit;
}

/* Pixels that are not square: some video, old and digital. */
static bool aspect(Rect *c, double *v, bool *own)
{
    static const struct { double v; const char *name; } all[] = {
        { 1, "aspect.square" }, { 10 / 11., "D1/DV NTSC" }, { 40 / 33., "D1/DV NTSC 16:9" }, { 59 / 54., "D1/DV PAL" }, { 118 / 81., "D1/DV PAL 16:9" }, { 4 / 3., "HDV 1080 / DVCPRO HD 720" }, { 1.5, "DVCPRO HD 1080" }, { 2, "aspect.anamorphic" } };
    enum { N = COUNT(all) + 1 };
    static char text[N][64];
    const char *names[N];
    int chosen = N - 1, was;
    bool hit = false;
    for (int i = 0; i < COUNT(all); i++) {
        snprintf(text[i], sizeof text[i], "%s  (%.4g)", tr(all[i].name), all[i].v);
        names[i] = text[i];
        if (fabs(*v - all[i].v) < 1e-3 && !*own) chosen = i;
    }
    names[N - 1] = tr("custom");
    was = chosen;
    if (dropdown(ui_id("aspect", 0), labelled(c, tr("project.aspect"), LABEL), names, N, NULL, &chosen) && chosen != was) {
        *own = chosen == N - 1;
        if (!*own) *v = all[chosen].v;
        hit = true;
    }
    if (chosen == N - 1) hit |= number_field(ui_id("aspect.own", 0), labelled(c, "", LABEL), v, .1, 10, 4, "");
    return hit;
}

static bool color_fields(Rect *c)
{
    const char *modes[CM_COUNT], *prints[PRINT_COUNT];
    char key[24];
    for (int i = 0; i < CM_COUNT; i++) { snprintf(key, sizeof key, "mode.%s", color_mode_ids[i]); modes[i] = tr(key); }
    for (int i = 0; i < PRINT_COUNT; i++) { snprintf(key, sizeof key, "print.%s", print_ids[i]); prints[i] = tr(key); }
    bool hit = dropdown(ui_id("mode", 0), labelled(c, tr("project.mode"), LABEL), modes, CM_COUNT, NULL, &now.mode);
    if (now.mode == CM_CMYK) hit |= dropdown(ui_id("print", 0), labelled(c, tr("project.print"), LABEL), prints, PRINT_COUNT, NULL, &now.print);
    return hit;
}

static void media_field(Rect *c)
{
    const char *names[] = { tr("media.link"), tr("media.folder"), tr("media.pack") };
    static const char *const about[] = { "media.link.about", "media.folder.about", "media.pack.about" };
    dropdown(ui_id("media", 0), labelled(c, tr("project.media"), LABEL), names, MEDIA_COUNT, NULL, &now.media);
    Rect t = *c;
    t.x0 += dp(LABEL);
    cut_top(c, draw_paragraph(t, 10, theme.muted, tr(about[now.media]), true) + dp(6));
}

static void folder_field(Rect *c)
{
    Rect r = labelled(c, tr("project.folder"), LABEL);
    if (library_prefs.folder[0] && small_button(ui_id("nofolder", 0), cut_right(&r, dp(22)), "close", tr("project.folder.later"), true)) { library_prefs.folder[0] = 0; library_save(); }
    Act a = ui_act(ui_id("folder", 0), r);
    draw_rect(r, dp(3), a.held ? theme.press : a.hot ? theme.hover : theme.raised);
    Rect t = r;
    draw_icon(cut_left(&t, dp(24)), "folder", 13, theme.muted);
    /* its end says more than its beginning */
    const char *s = library_prefs.folder;
    t.x1 -= dp(6);
    while (*s && text_dp(FONT_REGULAR, TEXT_SMALL, s) > rect_w(t) - dp(12)) utf8_next(&s);
    char shown[540];
    snprintf(shown, sizeof shown, "%s%s", s > library_prefs.folder ? "\xE2\x80\xA6" : "", s);
    draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, shown[0] ? theme.text : theme.muted, shown[0] ? shown : tr("project.folder.later"));
    if (a.hot && library_prefs.folder[0]) ui_tip(ui_id("folder", 0), r, library_prefs.folder);
    if (a.clicked) ask_folder(false);
}

static void name_field(Rect *c) { text_field(ui_id("name", 0), labelled(c, tr("project.name"), LABEL), now.name, sizeof now.name, ALIGN_LEFT); }

static void new_fields(Rect view)
{
    Rect c = scroll_begin(ui_id("fields", 0), view, &field_scroll);
    float top = c.y0;
    name_field(&c);
    folder_field(&c);
    media_field(&c);
    if (page_unit(&c, &now.page, LABEL)) touched();
    if (page_size(&c, &now.page)) touched();
    static const u32 papers_rgb[] = { 0, 0xFFFFFFFF, 0xFF000000 };
    if (page_shape(cut_top(&c, dp(132)), &now.page, now.paper == 3 ? color_rgb() : papers_rgb[now.paper])) touched();
    cut_top(&c, dp(8));
    if (resolution(&c, &now.page.dpi)) touched();
    if (color_fields(&c)) touched();
    const char *papers[] = { tr("paper.none"), tr("paper.white"), tr("paper.black"), tr("paper.color") };
    if (dropdown(ui_id("paper", 0), labelled(&c, tr("paper"), LABEL), papers, 4, NULL, &now.paper)) touched();
    if (aspect(&c, &now.page.aspect, &now.own_aspect)) touched();
    number_field(ui_id("canvases", 0), labelled(&c, tr("project.canvases"), LABEL), &now.canvases, 1, 100, 0, "");
    scroll_end(ui_id("fields", 0), view, &field_scroll, c.y0 - top);
}

static void new_view(Rect c, void *user)
{
    (void)user;
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    cut_bottom(&c, dp(12));
    groups(cut_left(&c, dp(132)));
    cut_left(&c, dp(12));
    new_fields(cut_right(&c, dp(304)));
    cut_right(&c, dp(16));
    templates(c);
    if (!dialog_is_open()) return;              /* two clicks on one */
    Template *t = now.editing[0] ? template_find(now.editing) : NULL;
    char s[128];
    if (t) snprintf(s, sizeof s, tr("template.save.on"), tr(t->name)); else str_copy(s, sizeof s, tr("template.save"));
    Answer a = dialog_foot(foot, tr("project.create"), true, s);
    if (a == DIALOG_THIRD) {
        if (t) { put(t); str_copy(now.preset, sizeof now.preset, t->id); template_changed(t); now.editing[0] = 0; notice_say(tr("template.saved"), false); }
        else {
            Template own = { .group = GROUP_MINE };
            snprintf(own.name, sizeof own.name, "%.6g \xC3\x97 %.6g %s", now.page.w, now.page.h, unit_names[now.page.unit]);
            added(&own, true);
        }
        ui_dirty_all();
    }
    if (a == DIALOG_NO) dialog_close();
    if (a == DIALOG_YES) finish();
}

void project_dialog_new(void)
{
    if (!now.made) { now.made = true; now.page.unit = UNIT_PX; now.page.ratio = now.page.w / now.page.h; str_copy(now.preset, sizeof now.preset, "screen/Full HD"); }
    str_copy(now.name, sizeof now.name, tr("project.untitled"));
    now.search[0] = now.editing[0] = 0;
    dialog_open("project.new", 960, 590, new_view, NULL);
}

void project_dialog_from(const char *id)
{
    project_dialog_new();
    const Template *t = template_find(id);
    if (!t) return;
    use(t);
    now.group = GROUP_FAVORITES;
}

/* ---- the one that is open ---- */

static double open_dpi, open_aspect;
static Unit open_unit;
static bool open_own;

static void edit_view(Rect c, void *user)
{
    (void)user;
    const Project *p = project_current();
    if (!p) { dialog_close(); return; }
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    name_field(&c);
    media_field(&c);
    int unit = (int)open_unit;
    if (dropdown(ui_id("unit", 0), labelled(&c, tr("size.unit"), LABEL), unit_names, UNIT_COUNT, NULL, &unit)) open_unit = (Unit)unit;
    resolution(&c, &open_dpi);
    aspect(&c, &open_aspect, &open_own);
    color_fields(&c);
    char key[24];
    snprintf(key, sizeof key, "mode.%s.about", color_mode_ids[now.mode]);
    c.x0 += dp(LABEL);
    draw_paragraph(c, 10, theme.muted, tr(key), true);
    Answer a = dialog_foot(foot, tr("apply"), true, NULL);
    if (a == DIALOG_STAY) return;
    dialog_close();
    if (a != DIALOG_YES) return;
    Edit e = { .kind = EDIT_PROJECT, .a = now.mode, .b = now.print, .c = (int)open_unit, .d = now.media + 1, .v = open_dpi, .m = { open_aspect } };
    str_copy(e.text, sizeof e.text, now.name);
    edit_do(e);
}

void project_dialog_edit(void)
{
    const Project *p = project_current();
    if (!p) return;
    str_copy(now.name, sizeof now.name, p->name);
    open_unit = p->unit;
    open_dpi = p->dpi;
    open_aspect = p->aspect;
    open_own = false;
    now.mode = (int)p->mode;
    now.print = (int)p->print;
    now.media = (int)p->media;
    dialog_open("project.settings", 420, 400, edit_view, NULL);
}