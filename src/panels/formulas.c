/* What the project works out by itself: its parameters, and the properties that have a formula. */
#include "app/commands.h"
#include "canvas/guides.h"
#include "canvas/ties.h"
#include "core/str.h"
#include "i18n/lang.h"
#include "panels/fx_props.h"
#include "panels/letters_panel.h"
#include "panels/panel.h"
#include "script/session.h"
#include "ui/widgets.h"

static Scroll scroll;
static char wrong[256];                 /* why the last one was not taken */
static char new_name[64], new_value[512], new_formula[512];
static int property;

static void title(Rect *c, const char *key)
{
    draw_text(cut_top(c, dp(18)), ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, theme.text, tr(key));
    cut_top(c, dp(2));
}

static void done(bool ok, const char *out, const ScriptError *e, void *user)
{
    (void)out; (void)user;
    wrong[0] = 0;
    if (!ok) session_why(e, wrong, sizeof wrong);
    ui_dirty_all();
}

static void run(const char *format, const char *a, const char *b)
{
    StrBuf s = { 0 };
    sb_printf(&s, format, a, b);
    session_run(s.s, done, NULL);
    sb_free(&s);
}

static bool is_name(const char *s)
{
    if (!*s || (*s >= '0' && *s <= '9')) return false;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_' || (u8)*s >= 0x80)) return false;
    return true;
}

/* The formula, that can be written again. */
static bool formula_field(u32 id, Rect r, const Project *p, const char *formula, char *out, size_t cap)
{
    StrBuf s = { 0 };
    host_show(p, formula, &s);
    str_copy(out, cap, s.n ? s.s : "");
    bool cut = s.n >= cap, given = text_field(id, rect_inset(r, dp(1)), out, cap, ALIGN_LEFT) && *out && !cut && strcmp(out, s.n ? s.s : "");
    ui_tip(id, r, s.n ? s.s : "");
    sb_free(&s);
    return given;
}

static void parameters(Rect *c, const Project *p)
{
    const Rules *r = p->rules;
    char s[512], quoted[80];
    title(c, "formulas.parameters");
    if (!r || !r->param.n) { cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.muted, tr("formulas.parameters.hint"), true)); cut_top(c, dp(ROW_GAP)); }
    for (int i = 0; r && i < r->param.n; i++) {
        const Param *v = &r->param.v[i];
        Rect row = cut_top(c, dp(ROW_H));
        cut_top(c, dp(ROW_GAP));
        snprintf(quoted, sizeof quoted, "\"%s\"", v->name);
        if (small_button(ui_id("forget", (int)v->id), cut_right(&row, dp(ROW_H)), "clear", tr("formulas.forget"), true)) run("doc.forget(%s)%s", quoted, "");
        draw_text(cut_left(&row, floorf(rect_w(row) * .36f)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, v->name);
        if (formula_field(ui_id("param", (int)v->id), row, p, v->formula, s, sizeof s)) run("%s = %s", v->name, s);
    }
    Rect row = cut_top(c, dp(ROW_H));
    cut_top(c, dp(ROW_GAP));
    Rect add = cut_right(&row, dp(ROW_H)), name = cut_left(&row, floorf(rect_w(row) * .36f) - dp(4));
    cut_left(&row, dp(4));
    text_field(ui_id("name", 0), rect_inset(name, dp(1)), new_name, sizeof new_name, ALIGN_LEFT);
    if (!new_name[0] && !text_field_open(ui_id("name", 0))) draw_text((Rect){ name.x0 + dp(6), name.y0, name.x1, name.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("formulas.name"));
    text_field(ui_id("value", 0), rect_inset(row, dp(1)), new_value, sizeof new_value, ALIGN_LEFT);
    if (small_button(ui_id("add", 0), add, "plus", tr("formulas.add"), is_name(new_name) && new_value[0])) {
        run("doc.param(\"%s\", %s)", new_name, new_value);
        new_name[0] = new_value[0] = 0;
    }
}

/* What the panel is about: an effect, a relation, a guide or the active layer. */
static u32 chosen(const Canvas *c)
{
    int fx = fx_picked(c), g = guides_chosen(c);
    u32 letter = letters_chosen(c);
    if (fx >= 0) return fx_of(c, canvas_layer(c))->v[fx].id;
    if (ties.chosen) for (int i = 0; i < c->relation.n; i++) if (c->relation.v[i].id == ties.chosen) return ties.chosen;
    if (letter) return letter;
    return g >= 0 ? c->guide.v[g].id : canvas_layer(c)->id;
}

static void adding(Rect *c, const Project *p, u32 id)
{
    char all[256], at[16];
    const char *names[40];
    int n = 0;
    StrBuf who = { 0 };
    str_copy(all, sizeof all, host_properties(p, id));
    for (char *s = strtok(all, " "); s && n < COUNT(names); s = strtok(NULL, " ")) names[n++] = s;
    if (!n || !host_name(p, id, &who)) { sb_free(&who); return; }
    property = iclamp(property, 0, n - 1);
    draw_text(cut_top(c, dp(18)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, who.s);
    Rect row = cut_top(c, dp(ROW_H));
    cut_top(c, dp(ROW_GAP));
    Rect add = cut_right(&row, dp(ROW_H));
    dropdown(ui_id("property", 0), cut_left(&row, floorf(rect_w(row) * .36f) - dp(4)), names, n, NULL, &property);
    cut_left(&row, dp(4));
    text_field(ui_id("formula", 0), rect_inset(row, dp(1)), new_formula, sizeof new_formula, ALIGN_LEFT);
    if (small_button(ui_id("bind", 0), add, "plus", tr("formulas.add"), new_formula[0] != 0)) {
        snprintf(at, sizeof at, "@%u", (unsigned)id);
        StrBuf s = { 0 };
        sb_printf(&s, "%s.%s", at, names[property]);
        run("%s = %s", s.s, new_formula);
        sb_free(&s);
        new_formula[0] = 0;
    }
    sb_free(&who);
}

static void formulas(Rect *c, const Project *p, Rect view)
{
    const Rules *r = p->rules;
    char s[512], what[64];
    if (!r || !r->bind.n) cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.muted, tr("formulas.hint"), true));
    for (int i = 0; r && i < r->bind.n; i++) {
        const Bind *b = &r->bind.v[i];
        Rect row = cut_top(c, dp(ROW_H * 2)), top = cut_top(&row, dp(ROW_H));
        cut_top(c, dp(ROW_GAP));
        if (row.y1 < view.y0 || top.y0 > view.y1) continue;     /* there may be thousands */
        StrBuf who = { 0 };
        snprintf(what, sizeof what, "@%u.%s", (unsigned)b->id, b->prop);
        if (small_button(ui_id("unbind", i), cut_right(&top, dp(ROW_H)), "clear", tr("formulas.unbind"), true)) run("%s = %s!", what, what);
        if (host_name(p, b->id, &who)) sb_printf(&who, ".%s", b->prop);
        draw_text(top, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, who.n ? who.s : what);
        sb_free(&who);
        if (formula_field(ui_id("bound", i), row, p, b->formula, s, sizeof s)) run("%s = %s", what, s);
    }
}

static void draw(Rect r, void *user)
{
    (void)user;
    const Project *p = project_current();
    const Canvas *cv = project_canvas();
    if (!cv) return;
    r = rect_inset(r, dp(8));
    if (wrong[0]) {
        float h = draw_paragraph(r, TEXT_SMALL, theme.danger, wrong, false);
        draw_paragraph(cut_bottom(&r, h), TEXT_SMALL, theme.danger, wrong, true);
        cut_bottom(&r, dp(6));
    }
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0;
    parameters(&c, p);
    cut_top(&c, dp(8));
    title(&c, "panel.formulas");
    adding(&c, p, chosen(cv));
    cut_top(&c, dp(4));
    formulas(&c, p, view);
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}

void panel_formulas_register(void)
{
    panel_add(&(Panel){ .id = "formulas", .works = true, .title = "panel.formulas", .icon = "formula", .home = HOME_RIGHT, .size = 256, .draw = draw });
}
