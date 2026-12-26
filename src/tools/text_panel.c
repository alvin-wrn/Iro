/* The properties of a text. */
#include "app/commands.h"
#include "core/str.h"
#include "doc/edit.h"
#include "doc/transform.h"
#include "files/resources.h"
#include "i18n/lang.h"
#include "tools/color.h"
#include "tools/font_picker.h"
#include "tools/links.h"
#include "tools/sections.h"
#include "tools/text_edit.h"

void notice_say(const char *text, bool bad);

static int picking;                     /* which of its other fonts is being chosen, or -1: its own */

/* How much bigger it is seen than its size says, where it begins. */
static double bigger(const Origin *o) { Affine a = affine_near(o->m, 0, 0); return hypot(a.m[1], a.m[4]); }

static void own_font(const FontFace *f)
{
    const Layer *l;
    Origin o = text_subject(&l);
    str_copy(o.family, sizeof o.family, f->is.family);
    str_copy(o.style, sizeof o.style, f->is.style);
    o.face = f->face;
    if (o.touches) notice_say(tr("text.touches.font"), false);
    text_apply(&o, f);
}

/* And from then on, what is there. */
static void put(Origin *o)
{
    const Layer *l;
    text_apply(o, NULL);
    *o = text_subject(&l);
}

static void with_spares(Origin *o, const Spare *v, int n)
{
    o->spare = (Spare *)v;
    o->spares = n;
    put(o);
}

static void spare_font(const FontFace *f)
{
    const Layer *l;
    const Project *p = project_current();
    Origin o = text_subject(&l);
    int n = imax(o.spares, picking + 1);
    if (picking > o.spares) return;
    Spare *v = mem_alloc((size_t)n * sizeof *v), *s = &v[picking];
    if (o.spares) memcpy(v, o.spare, (size_t)o.spares * sizeof *v);
    *s = (Spare){ .face = f->face };
    str_copy(s->family, sizeof s->family, f->is.family);
    str_copy(s->style, sizeof s->style, f->is.style);
    char where[520];                    /* one that the project brings is not found by its name */
    for (int i = 0; p && i < p->res.n; i++) { resource_where(p, &p->res.v[i], where, sizeof where); if (!_stricmp(where, f->where)) str_copy(s->res, sizeof s->res, p->res.v[i].name); }
    with_spares(&o, v, n);
    mem_free(v);
}

static bool font_row(u32 id, Rect row, const char *family, const char *style)
{
    Act a = ui_act(id, row);
    draw_rect(row, dp(3), a.held ? theme.press : a.hot ? theme.hover : theme.raised);
    draw_icon(cut_right(&row, dp(20)), "chevron", 12, theme.muted);
    row.x0 += dp(7);
    float w = draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, family);
    row.x0 += w + dp(6);
    if (style && _stricmp(style, "Regular") && rect_w(row) > dp(20)) draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, style);
    return a.clicked;
}

/* The others, in the order they are asked. */
static void spares(Rect *r, Origin *o)
{
    for (int i = 0; i < o->spares; i++) {
        Rect row = cut_top(r, dp(ROW_H));
        draw_icon(cut_left(&row, dp(16)), "chevron-right", 10, theme.muted);
        bool gone = small_button(ui_id("spare gone", i), cut_right(&row, dp(ROW_H)), "clear", tr("text.fallback.remove"), true);
        bool up = small_button(ui_id("spare up", i), cut_right(&row, dp(ROW_H)), "up", tr("text.fallback.up"), i > 0);
        cut_right(&row, dp(2));
        if (font_row(ui_id("spare", i), row, o->spare[i].family, o->spare[i].style)) { picking = i; font_picker_open(o->spare[i].family, o->spare[i].style, spare_font); }
        cut_top(r, dp(ROW_GAP));
        if (!gone && !up) continue;
        int n = o->spares;
        Spare *v = mem_alloc((size_t)n * sizeof *v);
        memcpy(v, o->spare, (size_t)n * sizeof *v);
        if (gone) memmove(v + i, v + i + 1, (size_t)(--n - i) * sizeof *v);
        else { Spare s = v[i]; v[i] = v[i - 1]; v[i - 1] = s; }
        with_spares(o, v, n);
        mem_free(v);
        return;
    }
    Rect row = cut_top(r, dp(ROW_H));
    Act a = ui_act(ui_id("spare new", 0), row);
    if (a.hot) draw_rect(row, dp(3), theme.hover);
    draw_icon(cut_left(&row, dp(16)), "plus", 10, a.hot ? theme.text : theme.muted);
    draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, a.hot ? theme.text : theme.muted, tr("text.fallback.add"));
    ui_tip(ui_id("spare new", 0), row, tr("text.fallback.tip"));
    if (a.clicked) { picking = o->spares; font_picker_open("", "Regular", spare_font); }
    cut_top(r, dp(ROW_GAP));
}

/* One of several icons; -1: none was chosen. */
static int icons(const char *id, Rect *row, const char *const *icon, const char *const *tip, int n, int now)
{
    int got = -1;
    for (int i = 0; i < n; i++) if (icon_button(ui_id(id, i), cut_left(row, dp(BUTTON_H)), icon[i], tr(tip[i]), now == i) && now != i) got = i;
    return got;
}

float text_options(Rect r, void *user)
{
    (void)user;
    static const char *const place_icons[] = { "text-free", "text-along", "text-inside" }, *const place_tips[] = { "text.place.free", "text.place.along", "text.place.inside" };
    static const char *const flow_icons[] = { "flow-across", "flow-down", "flow-upright" }, *const flow_tips[] = { "text.flow.across", "text.flow.down", "text.flow.upright" };
    static const char *const align_icons[] = { "align-left", "align-center", "align-right" }, *const align_tips[] = { "text.left", "text.center", "text.right" };
    static const char *const stand_icons[] = { "stand-top", "stand-middle", "stand-bottom", "stand-spread" }, *const stand_tips[] = { "text.stand.top", "text.stand.middle", "text.stand.bottom", "text.stand.spread" };
    const Layer *l;
    const Project *p = project_current();
    float y = r.y0;
    text_fonts();
    Origin o = text_subject(&l);
    const bool here = l || text_writing();
    double k = here ? bigger(&o) : 1, pt = p && p->unit != UNIT_PX ? p->dpi / 72 : 1, v;       /* as it is seen, after being scaled */
    int got;
    if (font_row(ui_id("font", 0), cut_top(&r, dp(ROW_H)), o.family, NULL)) { picking = -1; font_picker_open(o.family, o.style, own_font); }
    cut_top(&r, dp(ROW_GAP));
    /* the styles of that family */
    const FontList *all = fonts_now();
    const char *names[64];
    const FontFace *face[64];
    int n = 0, now = -1;
    for (int i = 0; i < all->n && n < COUNT(names); i++) {
        if (_stricmp(all->v[i].is.family, o.family)) continue;
        if (!_stricmp(all->v[i].is.style, o.style)) now = n;
        face[n] = &all->v[i];
        names[n++] = all->v[i].is.style;
    }
    if (dropdown(ui_id("style", 0), cut_top(&r, dp(ROW_H)), names, n, NULL, &now)) own_font(face[now]);
    cut_top(&r, dp(ROW_GAP));
    spares(&r, &o);

    Values f = values(&r, 2);
    v = o.size * k / pt;
    if (!o.fill && value_next(&f, ui_id("size", 0), tr("text.size"), &v, .5, 5000, true, pt != 1 || (p && p->unit != UNIT_PX) ? " pt" : " px")) { o.size = v * pt / k; put(&o); }
    v = o.tracking;
    if (value_next(&f, ui_id("tracking", 0), tr("text.tracking"), &v, -500, 5000, false, "")) { o.tracking = v; put(&o); }
    Rect lead = cut_top(&r, dp(ROW_H)), automatic = cut_right(&lead, dp(ROW_H));
    cut_right(&lead, dp(4));
    if (icon_button(ui_id("auto", 0), automatic, "leading", tr("text.leading.auto"), !o.leading)) { o.leading = o.leading ? 0 : 1.2; put(&o); }
    v = (o.leading ? o.leading : o.fill ? 1.1 : 1.2) * 100;
    if (o.leading) { if (value_field(ui_id("leading", 0), lead, tr("text.leading"), &v, 10, 1000, false, " %")) { o.leading = v / 100; put(&o); } }
    else { draw_text(lead, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("text.leading")); draw_text(lead, ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("text.leading.auto")); }
    cut_top(&r, dp(ROW_GAP));

    Rect row = cut_top(&r, dp(BUTTON_H));
    if ((got = icons("align", &row, align_icons, align_tips, 3, (int)o.align)) >= 0) { o.align = (TextAlign)got; put(&o); }
    cut_left(&row, dp(8));
    if ((got = icons("flow", &row, flow_icons, flow_tips, 3, (int)o.flow)) >= 0) { o.flow = (TextFlow)got; put(&o); }
    if (o.flow && icon_button(ui_id("columns", 0), cut_left(&row, dp(BUTTON_H)), "columns-right", tr("text.columns"), o.rightward)) { o.rightward = !o.rightward; put(&o); }
    cut_top(&r, dp(ROW_GAP));
    if (here) {
        row = cut_top(&r, dp(BUTTON_H));
        const Typeset *t = text_laid();
        if ((got = icons("place", &row, place_icons, place_tips, 3, (int)o.place)) >= 0 && t) {
            Origin *made = frame_place(&o, (TextPlace)got, t);
            text_apply(made, NULL);
            origin_free(made);
            return r.y0 - y;
        }
        const bool deep = o.place == TEXT_INSIDE || (o.place == TEXT_FREE && (o.flow ? o.wide : o.high) > 0);
        if (deep) {
            cut_left(&row, dp(8));
            if ((got = icons("stand", &row, stand_icons, stand_tips, 4, (int)o.stand)) >= 0) { o.stand = (TextStand)got; put(&o); }
        }
        cut_top(&r, dp(ROW_GAP));
        f = values(&r, 2);
        if (o.place == TEXT_ALONG) {
            v = o.slide;
            if (value_next(&f, ui_id("slide", 0), tr("text.slide"), &v, -1e5, 1e5, false, " px")) { o.slide = v; put(&o); }
            v = o.rise;
            if (value_next(&f, ui_id("rise", 0), tr("text.rise"), &v, -1e5, 1e5, false, " px")) { o.rise = v; put(&o); }
        } else if (o.place == TEXT_FREE) {
            v = o.wide;
            if (value_next(&f, ui_id("wide", 0), tr("text.wide"), &v, 0, 1e5, false, " px")) { frame_size(&o, v, o.high, t); put(&o); }
            v = o.high;
            if (value_next(&f, ui_id("high", 0), tr("text.high"), &v, 0, 1e5, false, " px")) { frame_size(&o, o.wide, v, t); put(&o); }
        }
    }
    bool fill = o.fill;
    if (toggle(ui_id("fill", 0), cut_top(&r, dp(ROW_H)), tr("text.fill"), &fill)) {
        const Typeset *t = text_laid();
        o.fill = fill;
        /* with nothing to fill it would do nothing: what it takes up now is its box */
        if (fill && here && t && !o.place && !((o.flow ? o.high : o.wide) > 0)) frame_size(&o, o.flow ? o.wide : ceil(t->box[2] - t->box[0]), o.flow ? ceil(t->box[2] - t->box[0]) : o.high, t);
        put(&o);
    }
    ui_tip(ui_id("fill", 0), (Rect){ r.x0, r.y0 - dp(ROW_H), r.x1, r.y0 }, tr("text.fill.tip"));
    cut_top(&r, dp(ROW_GAP));
    if (l && (l->origin->color | 0xFF000000u) != color_rgb()) {
        if (button(ui_id("color", 0), cut_top(&r, dp(BUTTON_H)), tr("text.color"), BUTTON_PLAIN, true)) { o.color = color_rgb(); put(&o); }
        cut_top(&r, dp(ROW_GAP));
    }
    if (here && canvas_layer(project_canvas())->origin && button(ui_id("letters", 0), cut_top(&r, dp(BUTTON_H)), tr("letters.open"), BUTTON_PLAIN, true)) command_run("layer.letters");
    link_text(&r);
    section_help(&r, text_writing() ? "tool.text.hint.writing" : "tool.text.hint");
    return r.y0 - y;
}
