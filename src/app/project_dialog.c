/* A new project; and what can be changed of one that is open. */
#include "app/app.h"
#include "app/files.h"
#include "app/presets.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "tools/color.h"
#include "ui/dialog.h"
#include "ui/widgets.h"

#define LABEL 84.f

static struct {
    bool made;                  /* it has values */
    char name[96];
    double w, h, dpi, canvases;
    Unit unit;
    int mode, print, paper;
    bool keep;                  /* the proportion */
    double ratio;
    int group, preset;
} now = { .w = 1920, .h = 1080, .dpi = 72, .canvases = 1, .paper = 1, .preset = 1 };

static Scroll scroll;

static int px(double v) { return iclamp((int)(v * unit_px(now.unit, now.dpi) + .5), 1, CANVAS_MOST); }
static double most(void) { return CANVAS_MOST / unit_px(now.unit, now.dpi); }

static void use(const PresetGroup *g, int i)
{
    const Preset *p = &g->v[i];
    now.preset = i;
    if (g->ratio) {             /* the longer side stays */
        double side = now.w > now.h ? now.w : now.h;
        now.w = p->w >= p->h ? side : side * p->w / p->h;
        now.h = p->w >= p->h ? side * p->h / p->w : side;
        now.keep = true;
    } else {
        now.w = p->w;
        now.h = p->h;
        now.unit = p->unit;
        now.dpi = p->dpi;
        now.mode = (int)p->mode;
        now.keep = false;
    }
    now.ratio = now.w / now.h;
}

/* ---- the left side ---- */

static void groups(Rect r)
{
    for (int i = 0; i < preset_group_count; i++) {
        Rect row = cut_top(&r, dp(24));
        cut_top(&r, dp(1));
        Act a = ui_act(ui_id("group", i), row);
        bool on = now.group == i;
        if (on || a.hot) draw_rect(row, dp(3), on ? theme.press : theme.raised);
        row.x0 += dp(8);
        draw_text(row, ALIGN_LEFT, on ? FONT_STRONG : FONT_REGULAR, TEXT_BODY, on ? theme.accent : theme.text, tr(preset_groups[i].name));
        if (a.clicked && !on) { now.group = i; now.preset = -1; scroll.y = 0; ui_dirty_all(); }
    }
}

static void presets(Rect view)
{
    const PresetGroup *g = &preset_groups[now.group];
    Rect c = scroll_begin(ui_id("presets", 0), view, &scroll);
    float top = c.y0;
    for (int i = 0; i < g->n; i++) {
        const Preset *p = &g->v[i];
        Rect row = cut_top(&c, dp(36));
        cut_top(&c, dp(2));
        Act a = ui_act(ui_id("preset", now.group * 64 + i), row);
        bool on = now.preset == i;
        draw_rect(row, dp(3), on ? theme.press : a.hot ? theme.hover : theme.raised);
        /* its shape says more than its name */
        Rect t = row, pic = cut_left(&t, dp(40));
        float k = dp(24) / (float)(p->w > p->h ? p->w : p->h), w = fmax2(dp(3), (float)p->w * k), h = fmax2(dp(3), (float)p->h * k);
        draw_rect(rect_round(rect((pic.x0 + pic.x1 - w) / 2, (pic.y0 + pic.y1 - h) / 2, w, h)), dp(1), on ? theme.accent : theme.muted);
        float cy = floorf((row.y0 + row.y1) / 2);
        char s[96], key[24];
        if (g->ratio) { draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, tr(p->name)); goto next; }
        draw_text((Rect){ t.x0, cy - dp(15), t.x1, cy }, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, tr(p->name));
        snprintf(key, sizeof key, "mode.%s", color_mode_ids[p->mode]);
        snprintf(s, sizeof s, "%g \xC3\x97 %g %s  \xC2\xB7  %g %s  \xC2\xB7  %s", p->w, p->h, unit_names[p->unit], p->dpi, tr("dpi"), tr(key));
        draw_text((Rect){ t.x0, cy, t.x1 - dp(4), cy + dp(14) }, ALIGN_LEFT, FONT_REGULAR, 10, theme.muted, s);
    next:
        if (a.clicked) { use(g, i); ui_set_focus(0); ui_dirty_all(); }
    }
    scroll_end(ui_id("presets", 0), view, &scroll, c.y0 - top);
}

/* ---- the right side ---- */

static void size_fields(Rect *c)
{
    int d = unit_decimals(now.unit);
    double w = now.w, h = now.h;
    if (number_field(ui_id("w", 0), labelled(c, tr("size.width"), LABEL), &w, .01, most(), d, "")) {
        now.w = w;
        if (now.keep) now.h = w / now.ratio;
        now.preset = -1;
    }
    if (number_field(ui_id("h", 0), labelled(c, tr("size.height"), LABEL), &h, .01, most(), d, "")) {
        now.h = h;
        if (now.keep) now.w = h * now.ratio;
        now.preset = -1;
    }
    Rect r = labelled(c, "", LABEL);
    if (icon_button(ui_id("keep", 0), cut_left(&r, dp(ROW_H)), "link", tr("size.keep"), now.keep)) { now.keep = !now.keep; now.ratio = now.w / now.h; }
    cut_left(&r, dp(4));
    const char *names[2] = { tr("size.portrait"), tr("size.landscape") };
    int o = now.w > now.h, was = o;
    if (segments(ui_id("turn", 0), r, names, 2, &o, 0) && o != was) {
        double t = now.w;
        now.w = now.h;
        now.h = t;
        now.ratio = 1 / now.ratio;
    }
    r = labelled(c, tr("size.unit"), LABEL);
    int unit = (int)now.unit;
    if (dropdown(ui_id("unit", 0), r, unit_names, UNIT_COUNT, NULL, &unit)) {
        double k = unit_px(now.unit, now.dpi) / unit_px((Unit)unit, now.dpi);
        now.unit = (Unit)unit;
        now.w *= k;
        now.h *= k;
    }
}

static void color_fields(Rect *c)
{
    const char *modes[CM_COUNT], *prints[PRINT_COUNT];
    char key[24];
    for (int i = 0; i < CM_COUNT; i++) { snprintf(key, sizeof key, "mode.%s", color_mode_ids[i]); modes[i] = tr(key); }
    for (int i = 0; i < PRINT_COUNT; i++) { snprintf(key, sizeof key, "print.%s", print_ids[i]); prints[i] = tr(key); }
    dropdown(ui_id("mode", 0), labelled(c, tr("project.mode"), LABEL), modes, CM_COUNT, NULL, &now.mode);
    if (now.mode == CM_CMYK) dropdown(ui_id("print", 0), labelled(c, tr("project.print"), LABEL), prints, PRINT_COUNT, NULL, &now.print);
}

static void note(Rect *c)
{
    char key[24];
    snprintf(key, sizeof key, "mode.%s.about", color_mode_ids[now.mode]);
    cut_top(c, dp(2));
    cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.muted, tr(key), true));
}

static bool name_field(Rect *c)
{
    return text_field(ui_id("name", 0), labelled(c, tr("project.name"), LABEL), now.name, sizeof now.name, ALIGN_LEFT);
}

static void create(void)
{
    static const u32 papers[] = { 0, 0xFFFFFFFF, 0xFF000000 };
    char layer[64], name[64];
    int w = px(now.w), h = px(now.h), n = (int)now.canvases;
    Project *p = project_new(now.name[0] ? now.name : tr("project.untitled"), (ColorMode)now.mode, (Print)now.print, now.dpi, now.unit);
    snprintf(layer, sizeof layer, "%s 1", tr("layer"));
    for (int i = 0; i < n; i++) {
        snprintf(name, sizeof name, "%s %d", tr("canvas"), i + 1);
        project_add(p, canvas_make(name, w, h, now.paper == 3 ? color_rgb() : papers[now.paper], layer), i);
    }
    p->active = 0;
    files_new(p);
}

static void new_view(Rect c, void *user)
{
    (void)user;
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    cut_bottom(&c, dp(12));
    groups(cut_left(&c, dp(132)));
    cut_left(&c, dp(12));
    Rect fields = cut_right(&c, dp(260));
    cut_right(&c, dp(14));
    presets(c);
    name_field(&fields);
    cut_top(&fields, dp(6));
    size_fields(&fields);
    number_field(ui_id("dpi", 0), labelled(&fields, tr("project.dpi"), LABEL), &now.dpi, 1, 9600, 0, tr("dpi"));
    cut_top(&fields, dp(6));
    color_fields(&fields);
    const char *papers[] = { tr("paper.none"), tr("paper.white"), tr("paper.black"), tr("paper.color") };
    dropdown(ui_id("paper", 0), labelled(&fields, tr("paper"), LABEL), papers, 4, NULL, &now.paper);
    number_field(ui_id("canvases", 0), labelled(&fields, tr("project.canvases"), LABEL), &now.canvases, 1, 100, 0, "");
    note(&fields);
    char s[96];
    int w = px(now.w), h = px(now.h);
    snprintf(s, sizeof s, "%d \xC3\x97 %d px  \xC2\xB7  %.1f Mpx", w, h, (double)w * h / 1e6);
    draw_text(foot, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
    Answer a = dialog_foot(foot, tr("project.create"), true, NULL);
    if (a == DIALOG_STAY) return;
    dialog_close();
    if (a == DIALOG_YES) create();
}

void project_dialog_new(void)
{
    if (!now.made) { now.made = true; now.unit = UNIT_PX; now.ratio = now.w / now.h; }
    now.name[0] = 0;
    str_copy(now.name, sizeof now.name, tr("project.untitled"));
    dialog_open("project.new", 780, 470, new_view, NULL);
}

/* ---- the one that is open ---- */

static void edit_view(Rect c, void *user)
{
    (void)user;
    const Project *p = project_current();
    if (!p) { dialog_close(); return; }
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    name_field(&c);
    int unit = (int)now.unit;
    if (dropdown(ui_id("unit", 0), labelled(&c, tr("size.unit"), LABEL), unit_names, UNIT_COUNT, NULL, &unit)) now.unit = (Unit)unit;
    number_field(ui_id("dpi", 0), labelled(&c, tr("project.dpi"), LABEL), &now.dpi, 1, 9600, 0, tr("dpi"));
    color_fields(&c);
    note(&c);
    Answer a = dialog_foot(foot, tr("apply"), true, NULL);
    if (a == DIALOG_STAY) return;
    dialog_close();
    if (a != DIALOG_YES) return;
    Edit e = { .kind = EDIT_PROJECT, .a = now.mode, .b = now.print, .c = (int)now.unit, .v = now.dpi };
    str_copy(e.text, sizeof e.text, now.name);
    edit_do(e);
}

void project_dialog_edit(void)
{
    const Project *p = project_current();
    if (!p) return;
    str_copy(now.name, sizeof now.name, p->name);
    double k = unit_px(now.unit, now.dpi) / unit_px(p->unit, p->dpi);      /* the size for a next one stays in pixels */
    now.w *= k;
    now.h *= k;
    now.unit = p->unit;
    now.dpi = p->dpi;
    now.mode = (int)p->mode;
    now.print = (int)p->print;
    dialog_open("project.settings", 380, 300, edit_view, NULL);
}
