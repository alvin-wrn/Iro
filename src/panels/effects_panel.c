/* The effects of the active layer, and what ties it to others. */
#include "core/str.h"
#include "doc/edit.h"
#include "doc/halo.h"
#include "doc/paint.h"
#include "i18n/lang.h"
#include "panels/halo_editor.h"
#include "panels/panel.h"
#include "tools/color.h"
#include "tools/tool.h"
#include "ui/menu.h"
#include "ui/widgets.h"

static Scroll scroll;

/* What is shown goes ahead of the project while something is dragged: making an effect
   takes longer than drawing the panel. */
static struct { Effects now; const Effects *from; u32 layer, ticket; } list;

static void follow(const Layer *l)
{
    bool dragging = in.down[MOUSE_LEFT] || in.down[MOUSE_RIGHT];
    if (list.layer == l->id && (list.from == l->fx || dragging || !paint_landed(list.ticket))) return;
    list.layer = l->id;
    list.from = l->fx;
    if (l->fx) list.now = *l->fx; else memset(&list.now, 0, sizeof list.now);
}

static void send(bool dragged)
{
    edit_do((Edit){ .kind = EDIT_LAYER_EFFECTS, .layer = list.layer, .fx = list.now.n ? effects_new(&list.now) : NULL, .gesture = dragged ? ui_gesture() : 0 });
    list.ticket = paint_ticket();
    ui_dirty_all();
}

static void add(void *kind)
{
    if (list.now.n == FX_MOST) return;
    list.now.v[list.now.n++] = fx_usual((FxKind)(intptr_t)kind);
    send(false);
}

/* The halos asked for most, ready made. */
static void add_halo(void *preset)
{
    if (list.now.n == FX_MOST) return;
    list.now.v[list.now.n++] = halo_preset((int)(intptr_t)preset);
    send(false);
}

static void adding(Rect r)
{
    if (!button(ui_id("add", 0), r, tr("fx.add"), BUTTON_PLAIN, list.now.n < FX_MOST)) return;
    static const int ready[] = { 0, 1, 3 };
    MenuItem m[FX_KINDS + COUNT(ready)] = { 0 };
    char key[32];
    int n = 0;
    for (int k = -1; k < FX_KINDS; k++) {               /* the halo goes first, with those made of it */
        int i = k < 0 ? FX_HALO : k;
        if (k == FX_HALO) continue;
        snprintf(key, sizeof key, "fx.%s", fx_info[i].id);
        str_copy(m[n].label, sizeof m[n].label, tr(key));
        m[n].group = k >= 0;
        m[n].run = add;
        m[n++].user = (void *)(intptr_t)i;
        for (int q = 0; k < 0 && q < COUNT(ready); q++) {
            snprintf(key, sizeof key, "halo.%s", halo_preset_ids[ready[q]]);
            str_copy(m[n].label, sizeof m[n].label, tr(key));
            m[n].run = add_halo;
            m[n++].user = (void *)(intptr_t)ready[q];
        }
    }
    menu_open(m, n, r);
}

static void one(Rect *c, int i)
{
    Fx *f = &list.now.v[i];
    const FxInfo *info = &fx_info[f->kind];
    char key[48];
    Rect r = cut_top(c, dp(ROW_H));
    cut_top(c, dp(2));
    if (small_button(ui_id("fxshow", i), cut_left(&r, dp(ROW_H)), f->off ? "eye-off" : "eye", tr("layer.show"), true)) { f->off = !f->off; send(false); }
    if (small_button(ui_id("fxdelete", i), cut_right(&r, dp(ROW_H)), "clear", tr("fx.delete"), true)) {
        memmove(f, f + 1, (size_t)(--list.now.n - i) * sizeof *f);
        send(false);
        return;
    }
    if (i > 0 && small_button(ui_id("fxup", i), cut_right(&r, dp(ROW_H)), "swap", tr("fx.before"), true)) {
        Fx t = f[-1];
        f[-1] = *f;
        *f = t;
        send(false);
        return;
    }
    cut_left(&r, dp(4));
    snprintf(key, sizeof key, "fx.%s", info->id);
    draw_text(r, ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, f->off ? theme.muted : theme.text, tr(key));
    bool moved = false, set = false;
    if (f->kind == FX_HALO) {
        bool dragged = false;
        if (halo_editor(c, f, i, list.layer, &dragged)) { moved = dragged; set = !dragged; }
    }
    else for (int k = 0; k < info->values; k++) {
        const FxValue *v = &info->value[k];
        int id = i * FX_VALUES + k;
        snprintf(key, sizeof key, "fx.%s.%s", info->id, v->id);
        if (v->lo == v->hi) {
            bool on = f->v[k] != 0;
            if (toggle(ui_id("fxflag", id), cut_top(c, dp(20)), tr(key), &on)) { f->v[k] = on; set = true; }
            continue;
        }
        double d = f->v[k];
        if (slider(ui_id("fxvalue", id), cut_top(c, dp(ROW_H)), tr(key), &d, v->lo, v->hi, v->curve, v->unit)) { f->v[k] = (float)d; moved = true; }
        cut_top(c, dp(ROW_GAP));
    }
    if (f->kind == FX_COLOR) {
        Rect row = cut_top(c, dp(BUTTON_H));
        float half = floorf((rect_w(row) - dp(4)) / 2);
        if (button(ui_id("white", i), cut_left(&row, half), tr("white.choose"), BUTTON_PLAIN, true)) tool_choose("white");
        cut_left(&row, dp(4));
        if (button(ui_id("auto", i), row, tr("white.auto"), BUTTON_PLAIN, true)) edit_do((Edit){ .kind = EDIT_LAYER_WHITE, .layer = list.layer });
    }
    if (moved || set) send(moved);
    cut_top(c, dp(8));
}

/* ---- links ---- */

typedef VEC(const char *) Names;
typedef VEC(u32) Ids;

/* One among several layers, or none. */
static void choose(Rect *c, const char *key, const Names *names, const Ids *ids, u32 now, EditKind kind)
{
    int at = 0;
    for (int i = 0; i < ids->n; i++) if (ids->v[i] == now) at = i;
    draw_text(cut_top(c, dp(18)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(key));
    if (dropdown(ui_id(key, 0), cut_top(c, dp(ROW_H)), names->v, names->n, NULL, &at)) edit_do((Edit){ .kind = kind, .layer = list.layer, .a = (int)ids->v[at] });
    cut_top(c, dp(ROW_GAP));
}

static void links(Rect *c, const Project *p, const Canvas *cv, const Layer *l)
{
    Names names = { 0 };
    Ids ids = { 0 };
    draw_text(cut_top(c, dp(18)), ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, theme.text, tr("links"));
    vec_push(&names, tr("links.none"));
    vec_push(&ids, 0);
    for (int i = cv->layer.n - 1; i >= 0; i--) {
        const Layer *o = &cv->layer.v[i];
        if (o == l || canvas_follows(cv, o->id, l->id)) continue;
        vec_push(&names, o->name);
        vec_push(&ids, o->id);
    }
    choose(c, "links.follow", &names, &ids, l->follow, EDIT_LAYER_FOLLOW);
    if (l->origin && l->origin->kind == ORIGIN_TEXT) {
        u32 now = 0;
        names.n = ids.n = 1;
        for (int k = 0; k < p->canvas.n; k++) for (int i = p->canvas.v[k]->layer.n - 1; i >= 0; i--) {
            const Layer *o = &p->canvas.v[k]->layer.v[i];
            if (o == l || !o->origin || o->origin->kind != ORIGIN_TEXT) continue;
            vec_push(&names, o->name);
            vec_push(&ids, o->id);
            if (l->twins && o->twins == l->twins && !now) now = o->id;
        }
        choose(c, "links.text", &names, &ids, now, EDIT_LAYER_TWIN);
    }
    vec_free(&names);
    vec_free(&ids);
    cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.muted, tr("links.hint"), true));
}

static void draw(Rect r, void *user)
{
    (void)user;
    const Canvas *cv = project_canvas();
    if (!cv) return;
    const Layer *l = canvas_layer(cv);
    follow(l);
    r = rect_inset(r, dp(8));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0;
    draw_text(cut_top(&c, dp(18)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, l->name);
    cut_top(&c, dp(ROW_GAP));
    adding(cut_top(&c, dp(BUTTON_H)));
    cut_top(&c, dp(8));
    for (int i = 0; i < list.now.n; i++) one(&c, i);
    if (list.now.n && button(ui_id("bake", 0), cut_top(&c, dp(BUTTON_H)), tr("layer.bake"), BUTTON_PLAIN, true)) edit_do((Edit){ .kind = EDIT_LAYER_BAKE, .layer = l->id });
    cut_top(&c, dp(12));
    links(&c, project_current(), cv, l);
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}

void panel_effects_register(void)
{
    panel_add(&(Panel){ .id = "effects", .works = true, .title = "panel.effects", .icon = "effects", .home = HOME_RIGHT, .size = 256, .draw = draw });
}
