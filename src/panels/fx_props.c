#include "panels/fx_props.h"
#include "canvas/guides.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "dock/dock.h"
#include "i18n/lang.h"
#include "panels/fill_editor.h"
#include "panels/halo_editor.h"
#include "tools/tool.h"
#include "ui/values.h"

const char *const fx_icons[FX_KINDS] = { "fx-blur", "fx-halo", "fx-color", "fx-levels", "fx-fill" };

/* Those of the active layer. What is shown goes ahead of the project while something is
   dragged: making an effect takes longer than drawing the panel. */
static struct { Effects now; const Effects *from; u32 layer, ticket; } list;
static struct { u32 layer; int at; u32 ticket; } pick;

static void follow(const Layer *l)
{
    bool dragging = in.down[MOUSE_LEFT] || in.down[MOUSE_RIGHT];
    if (list.layer == l->id && (list.from == l->fx || dragging || !paint_landed(list.ticket))) return;
    list.layer = l->id;
    list.from = l->fx;
    if (l->fx) list.now = *l->fx; else memset(&list.now, 0, sizeof list.now);
}

const Effects *fx_of(const Canvas *c, const Layer *l)
{
    follow(canvas_layer(c));
    const Effects *e = l->id == list.layer ? &list.now : l->fx;
    return e && e->n ? e : NULL;
}

static void put(u32 layer, const Effects *e, u32 gesture)
{
    edit_do((Edit){ .kind = EDIT_LAYER_EFFECTS, .layer = layer, .fx = e->n ? effects_new(e) : NULL, .gesture = gesture });
    if (layer == list.layer) { if (e != &list.now) list.now = *e; list.ticket = paint_ticket(); }
    ui_dirty_all();
}

int fx_picked(const Canvas *c)
{
    if (!pick.layer || !c) return -1;
    if (canvas_layer(c)->id != pick.layer) {
        if (paint_landed(pick.ticket)) pick.layer = 0;          /* another one was chosen since then */
        return -1;
    }
    const Effects *e = fx_of(c, canvas_layer(c));
    if (guides_chosen(c) >= 0 || !e || pick.at >= e->n) { pick.layer = 0; return -1; }
    return pick.at;
}

void fx_pick(const Canvas *c, u32 layer, int i)
{
    pick.layer = i < 0 ? 0 : layer;
    pick.at = i;
    if (i < 0) return;
    if (canvas_layer(c)->id != layer) edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = layer });
    pick.ticket = paint_ticket();
    if (!dock_is_visible("tool-options")) dock_open("tool-options");
    ui_dirty_all();
}

void fx_add(Fx f)
{
    const Canvas *c = project_canvas();
    if (!c) return;
    follow(canvas_layer(c));
    if (list.now.n == FX_MOST) return;
    int at = list.now.n;                /* a colour is that of the layer, and not that of its shadow too */
    for (int i = at - 1; i >= 0 && f.kind == FX_FILL; i--) if (list.now.v[i].kind == FX_HALO) at = i;
    memmove(&list.now.v[at + 1], &list.now.v[at], (size_t)(list.now.n++ - at) * sizeof *list.now.v);
    list.now.v[at] = f;
    put(list.layer, &list.now, 0);
    fx_pick(c, list.layer, at);
}

static bool take(const Canvas *c, u32 layer, Effects *e)
{
    int k = canvas_find_layer(c, layer);
    const Effects *now = k < 0 ? NULL : fx_of(c, &c->layer.v[k]);
    if (now) *e = *now; else memset(e, 0, sizeof *e);
    return k >= 0;
}

void fx_turn(const Canvas *c, u32 layer, int i)
{
    Effects e;
    if (!take(c, layer, &e) || i >= e.n) return;
    e.v[i].off = !e.v[i].off;
    put(layer, &e, 0);
}

void fx_turn_all(const Canvas *c, u32 layer, bool on)
{
    Effects e;
    if (!take(c, layer, &e)) return;
    for (int i = 0; i < e.n; i++) e.v[i].off = !on;
    put(layer, &e, 0);
}

static void cut(Effects *e, int i)
{
    memmove(&e->v[i], &e->v[i + 1], (size_t)(--e->n - i) * sizeof *e->v);
}

void fx_remove(const Canvas *c, u32 layer, int i)
{
    Effects e;
    if (!take(c, layer, &e) || i >= e.n) return;
    cut(&e, i);
    put(layer, &e, 0);
    if (pick.layer == layer && pick.at >= i) pick.at == i ? (void)(pick.layer = 0) : (void)pick.at--;
}

void fx_move(const Canvas *c, u32 from, int i, u32 to, int at, bool copy)
{
    Effects a, b;
    u32 gesture = ui_gesture();             /* the two layers in a single step */
    if (!take(c, from, &a) || i >= a.n || !take(c, to, &b) || (b.n == FX_MOST && (from != to || copy))) return;
    Fx f = a.v[i];
    if (from == to && !copy) {
        if (at > i) at--;
        if (at == i) return;
        cut(&b, i);
    }
    at = iclamp(at, 0, b.n);
    memmove(&b.v[at + 1], &b.v[at], (size_t)(b.n++ - at) * sizeof *b.v);
    b.v[at] = f;
    if (from != to && !copy) { cut(&a, i); put(from, &a, gesture); }
    put(to, &b, gesture);
    fx_pick(c, to, at);
}

/* ---- the properties ---- */

float fx_props(Rect r, const Canvas *c, int i)
{
    const Layer *l = canvas_layer(c);
    float top = r.y0;
    follow(l);
    Fx *f = &list.now.v[i];
    const FxInfo *info = &fx_info[f->kind];
    char key[48];
    Rect head = cut_top(&r, dp(ROW_H));
    if (small_button(ui_id("fxdelete", 0), cut_right(&head, dp(ROW_H)), "trash", tr("fx.delete"), true)) { fx_remove(c, l->id, i); return r.y0 - top; }
    if (icon_button(ui_id("fxshow", 0), cut_right(&head, dp(ROW_H)), f->off ? "eye-off" : "eye", tr("layer.show"), false)) fx_turn(c, l->id, i);
    draw_icon(cut_left(&head, dp(20)), fx_icons[f->kind], 14, theme.accent);
    snprintf(key, sizeof key, "fx.%s", info->id);
    cut_left(&head, draw_text(head, ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, theme.text, tr(key)) + dp(8));
    draw_text(head, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, l->name);
    cut_top(&r, dp(ROW_GAP));
    bool moved = false, set = false;
    bool own = f->kind == FX_HALO || f->kind == FX_FILL;
    if (own) {
        bool dragged = false;
        if (f->kind == FX_HALO ? halo_editor(&r, f, i, l->id, &dragged) : fill_editor(&r, f, i, l->id, &dragged)) { moved = dragged; set = !dragged; }
    }
    Values flow = values(&r, 2);
    if (!own) for (int k = 0; k < info->values; k++) {
        const FxValue *v = &info->value[k];
        int id = i * FX_VALUES + k;
        snprintf(key, sizeof key, "fx.%s.%s", info->id, v->id);
        if (v->lo == v->hi) {
            bool on = f->v[k] != 0;
            if (toggle(ui_id("fxflag", id), cut_top(&r, dp(20)), tr(key), &on)) { f->v[k] = on; set = true; }
            continue;
        }
        double d = f->v[k];
        if (value_next(&flow, ui_id("fxvalue", id), tr(key), &d, v->lo, v->hi, v->curve > 1, v->unit)) { f->v[k] = (float)d; moved = true; }
    }
    if (f->kind == FX_COLOR) {
        Rect row = cut_top(&r, dp(BUTTON_H));
        float half = floorf((rect_w(row) - dp(4)) / 2);
        if (button(ui_id("white", 0), cut_left(&row, half), tr("white.choose"), BUTTON_PLAIN, true)) tool_choose("white");
        cut_left(&row, dp(4));
        if (button(ui_id("auto", 0), row, tr("white.auto"), BUTTON_PLAIN, true)) edit_do((Edit){ .kind = EDIT_LAYER_WHITE, .layer = l->id });
    }
    if (moved || set) put(l->id, &list.now, moved ? ui_gesture() : 0);
    return r.y0 - top;
}
