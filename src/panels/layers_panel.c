/* The layers of the active canvas with its guides, in their groups, the top one first. */
#include "app/commands.h"
#include "canvas/aims.h"
#include "canvas/guides.h"
#include "canvas/handles.h"
#include "canvas/ties.h"
#include "core/str.h"
#include "doc/edit.h"
#include "doc/refs.h"
#include "i18n/lang.h"
#include "panels/folds.h"
#include "panels/fx_props.h"
#include "panels/panel.h"
#include "panels/picks.h"
#include "panels/thumbs.h"
#include "panels/tie_props.h"
#include "tools/color.h"
#include "ui/list.h"
#include "ui/menu.h"
#include "ui/values.h"

#define ROW 34.f
#define LOW 24.f                /* that of a guide or of a group */
#define STEP 12.f               /* how much further in is what is in a group */

static Scroll scroll;
static List list;
/* An effect as one more thing of the list: never the number of a layer. */
static u32 fx_item(u32 layer, int i) { return 1u << 31 | layer * FX_MOST | (u32)i; }

/* How the active one joins with those under it. */
static void mixing(Rect *c, const Layer *l)
{
    const char *names[BLEND_COUNT];
    u8 groups[BLEND_COUNT];
    char key[40];
    for (int i = 0; i < BLEND_COUNT; i++) {
        snprintf(key, sizeof key, "blend.%s", blend_ids[i]);
        names[i] = tr(key);
        groups[i] = (u8)blend_group((Blend)i);
    }
    int blend = (int)l->blend;
    Rect row = cut_top(c, dp(ROW_H));
    if (dropdown(ui_id("blend", 0), row, names, BLEND_COUNT, groups, &blend)) edit_do((Edit){ .kind = EDIT_LAYER_BLEND, .a = blend });
    cut_top(c, dp(ROW_GAP));
    row = cut_top(c, dp(ROW_H));
    Rect marks = cut_right(&row, dp(ROW_H * 2 + 2));
    if (icon_button(ui_id("alpha", 0), cut_left(&marks, dp(ROW_H)), "keep-alpha", tr("layer.keep.alpha"), l->keep_alpha))
        edit_do((Edit){ .kind = EDIT_LAYER_KEEP_ALPHA, .a = !l->keep_alpha });
    if (icon_button(ui_id("lock", 0), cut_right(&marks, dp(ROW_H)), l->locked ? "lock" : "unlock", tr("layer.lock"), l->locked))
        edit_do((Edit){ .kind = EDIT_LAYER_LOCKED, .a = !l->locked });
    /* while it is dragged the number goes ahead of the project */
    static double opacity;
    static u32 of, gesture;
    if (of != l->id || gesture != ui_gesture() || !in.down[MOUSE_LEFT]) opacity = l->opacity;
    if (value_field(ui_id("opacity", 0), cut_left(&row, fmin2(rect_w(row) - dp(8), dp(118))), tr("layer.opacity"), &opacity, 0, 100, false, " %")) {
        of = l->id;
        gesture = ui_gesture();
        edit_do((Edit){ .kind = EDIT_LAYER_OPACITY, .a = (int)opacity, .gesture = gesture });
    }
    cut_top(c, dp(ROW_GAP + 2));
}

/* The eye at the left, and what is left of the row for the rest. */
static Rect begin(const Nested *n, Rect r, bool hidden, bool veiled, Act *a)
{
    Rect hit = r, eye = cut_left(&hit, dp(24));
    *a = list_row(&list, n->id, r, hit, picks_has(n->id));
    if (small_button(ui_id("eye", (int)n->id), eye, hidden || veiled ? "eye-off" : "eye", tr("layer.show"), !veiled || hidden))
        edit_do((Edit){ .kind = EDIT_NODE_HIDDEN, .node = n->id, .a = !hidden });
    cut_left(&hit, dp(STEP) * (float)imin(n->depth, 8));
    return hit;
}

/* What a click does to what is chosen. With several, a drag takes them all, and only a click leaves one. */
static void choose(const Canvas *c, u32 id, Act a)
{
    if (a.pressed || a.menu) { fx_pick(c, 0, -1); ties.chosen = 0; }
    if (a.pressed) handles_show(id);
    PickHow how = in.shift ? PICK_RANGE : in.ctrl ? PICK_MORE : PICK_ONE;
    bool several = picks_count() > 1 && picks_has(id);
    if (a.menu && !picks_has(id)) picks_choose(c, id, PICK_ONE);
    if (a.pressed && (how != PICK_ONE || !several)) picks_choose(c, id, how);
    if (a.clicked && how == PICK_ONE && several && !list.dragging) picks_choose(c, id, PICK_ONE);
}

static void name_of(u32 id, Rect t, const char *name, const char *now, u32 color, bool on)
{
    char s[96];
    str_copy(s, sizeof s, list.renaming == id ? name : now);
    if (!list_name(&list, id, t, s, 64, color, on)) return;
    Edit e = { .kind = EDIT_NODE_NAME, .node = id };
    str_copy(e.text, sizeof e.text, s);
    edit_do(e);
}

static void guide_row(const Canvas *c, const Nested *n, Rect r)
{
    static const char *const icons[GUIDE_SHAPES] = { "guide-angle", "guide-arc", "guide-curve" };
    const Guide *g = &c->guide.v[canvas_find_guide(c, n->id)];
    Act a;
    char name[80];
    Rect t = begin(n, r, g->hidden, g->veiled, &a);
    cut_left(&t, dp(g->layer ? 3 + STEP : 3));
    draw_icon(cut_left(&t, dp(18)), icons[g->shape], 14, guide_unseen(g) ? color_alpha(guides_color(g), .4f) : guides_color(g));
    cut_left(&t, dp(6));
    cut_right(&t, dp(4));
    if (guide_still(g)) draw_icon(cut_right(&t, dp(16)), "lock", 12, theme.muted);
    if (g->layer) draw_icon(cut_right(&t, dp(16)), "anchor", 12, theme.muted);
    ties_name(c, &(End){ .kind = END_GUIDE, .id = g->id }, name, sizeof name);
    name_of(g->id, t, name, name, guide_unseen(g) ? theme.muted : theme.text, picks_has(g->id));
    if (a.pressed && a.twice) list_rename(&list, g->id, name); else choose(c, g->id, a);
    if (a.menu) command_menu("guide", (Rect){ in.x, in.y, in.x, in.y });
}

static void group_row(const Canvas *c, const Nested *n, Rect r)
{
    const Group *g = &c->group.v[canvas_find_group(c, n->id)];
    Act a;
    bool veiled = false, folds = false;
    for (int i = nest_find(c, n->up); i >= 0; i = nest_find(c, c->tree.v[i].up)) { int k = canvas_find_group(c, c->tree.v[i].id); veiled |= k >= 0 && c->group.v[k].hidden; }
    Rect t = begin(n, r, g->hidden, veiled, &a), open = cut_left(&t, dp(16));
    folds = a.pressed && ui_over(open);
    draw_icon(open, g->folded ? "chevron-right" : "chevron", 11, theme.muted);
    draw_icon(cut_left(&t, dp(18)), "folder", 14, g->hidden || veiled ? theme.muted : theme.accent);
    cut_left(&t, dp(6));
    cut_right(&t, dp(4));
    if (g->locked) draw_icon(cut_right(&t, dp(16)), "lock", 12, theme.muted);
    name_of(g->id, t, g->name, g->name, g->hidden || veiled ? theme.muted : theme.text, picks_has(g->id));
    if (folds) { edit_do((Edit){ .kind = EDIT_GROUP_FOLD, .node = g->id, .a = !g->folded }); list.held = 0; }
    else if (a.pressed && a.twice) list_rename(&list, g->id, g->name);
    else choose(c, g->id, a);
    if (a.menu) command_menu("group", (Rect){ in.x, in.y, in.x, in.y });
}

static void fx_row(const Canvas *c, const Layer *l, int i, int depth, Rect r)
{
    const Fx *f = &fx_of(c, l)->v[i];
    u32 item = fx_item(l->id, i);
    bool on = l == canvas_layer(c) && fx_picked(c) == i, dim = f->off || layer_unseen(l);
    char key[32];
    Rect hit = r, eye = cut_left(&hit, dp(24));
    Act a = list_row(&list, item, r, hit, on);
    if (small_button(ui_id("fxeye", (int)item), eye, f->off ? "eye-off" : "eye", tr("layer.show"), !layer_unseen(l))) fx_turn(c, l->id, i);
    cut_left(&hit, dp(STEP) * (float)imin(depth + 2, 10) + dp(3));
    draw_icon(cut_left(&hit, dp(18)), fx_icons[f->kind], 14, dim ? theme.muted : theme.accent);
    cut_left(&hit, dp(6));
    snprintf(key, sizeof key, "fx.%s", fx_info[f->kind].id);
    draw_text(hit, ALIGN_LEFT, on ? FONT_STRONG : FONT_REGULAR, TEXT_SMALL, dim ? theme.muted : theme.text, tr(key));
    if (a.pressed || a.menu) { ties.n = 0; picks_choose(c, l->id, PICK_ONE); fx_pick(c, l->id, i); }
    if (a.menu) command_menu("fx", (Rect){ in.x, in.y, in.x, in.y });
}

/* The folder of the guides of a layer, or of its effects: a click anywhere on it opens or closes it. at: its place in the tree. */
static void folder_row(const Canvas *c, const Layer *l, int at, Fold f, Rect r)
{
    const Nested *n = &c->tree.v[at];
    const Effects *e = f == FOLD_EFFECTS ? fx_of(c, l) : NULL;
    int end = nest_end(c, at), count = e ? e->n : end - at - 1;
    bool shown = false, open = fold_is_open(l->id, f), unseen = layer_unseen(l);
    for (int i = 0; e && i < e->n; i++) shown |= !e->v[i].off;
    for (int i = at + 1; !e && i < end; i++) shown |= !c->guide.v[canvas_find_guide(c, c->tree.v[i].id)].hidden;
    int id = (int)(l->id * FOLDS + (u32)f);
    Rect t = r, eye = cut_left(&t, dp(24));
    Act a = ui_act(ui_id("folder", id), t);
    if (a.hot) draw_rect(r, dp(3), theme.raised);
    if (small_button(ui_id("foldereye", id), eye, shown ? "eye" : "eye-off", tr("layer.show"), !e || !unseen)) {
        if (e) fx_turn_all(c, l->id, !shown);
        else {
            Edit hide = { .kind = EDIT_NODE_HIDDEN, .a = shown, .nids = count, .ids = mem_alloc((size_t)count * sizeof *hide.ids) };
            for (int i = 0; i < count; i++) hide.ids[i] = c->tree.v[at + 1 + i].id;
            edit_do(hide);
        }
    }
    cut_left(&t, dp(STEP) * (float)imin(n->depth + 1, 9));
    draw_icon(cut_left(&t, dp(16)), open ? "chevron" : "chevron-right", 11, theme.muted);
    draw_icon(cut_left(&t, dp(18)), e ? "effects" : "guide", 14, theme.muted);
    cut_left(&t, dp(6));
    char s[16];
    snprintf(s, sizeof s, "%d", count);
    draw_text(cut_right(&t, dp(24)), ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
    draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, shown && !(e && unseen) ? theme.text : theme.muted, tr(e ? "layer.effects" : "panel.guides"));
    if (a.pressed) fold_set(l->id, f, !open);
}

/* The references of a layer, or of the canvas when layer is 0: the folder, and each kind of them. What is
   not seen does not pull either. */
static void show_refs(u32 layer, int marks) { edit_do((Edit){ .kind = EDIT_NODE_REFS, .node = layer, .a = marks }); }

static void refs_folder(u32 layer, int marks, bool unseen, int depth, Rect r)
{
    int id = (int)(layer * FOLDS + FOLD_REFS), count = 0;
    bool open = fold_is_open(layer, FOLD_REFS);
    char s[16];
    Rect t = r, eye = cut_left(&t, dp(24));
    Act a = ui_act(ui_id("folder", id), t);
    if (a.hot) draw_rect(r, dp(3), theme.raised);
    if (small_button(ui_id("foldereye", id), eye, marks ? "eye" : "eye-off", tr("layer.show"), true)) show_refs(layer, marks ? 0 : REFS_ALL);
    cut_left(&t, dp(STEP) * (float)imin(depth + 1, 9));
    draw_icon(cut_left(&t, dp(16)), open ? "chevron" : "chevron-right", 11, theme.muted);
    draw_icon(cut_left(&t, dp(18)), "refs", 14, theme.muted);
    cut_left(&t, dp(6));
    for (int k = 0; k < REF_GROUPS; k++) count += marks >> k & 1;
    snprintf(s, sizeof s, "%d", count);
    if (count) draw_text(cut_right(&t, dp(24)), ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
    draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, marks && !unseen ? theme.text : theme.muted, tr("refs"));
    if (a.pressed) fold_set(layer, FOLD_REFS, !open);
}

static void ref_row(u32 layer, int marks, bool unseen, int k, int depth, Rect r)
{
    char key[32];
    bool on = marks >> k & 1;
    Act a = ui_act(ui_id("ref", (int)(layer * 8 + (u32)k)), r);
    if (a.hot) draw_rect(r, dp(3), theme.raised);
    draw_icon(cut_left(&r, dp(24)), on ? "eye" : "eye-off", 14, a.hot ? theme.text : theme.muted);
    cut_left(&r, dp(STEP) * (float)imin(depth + 2, 10) + dp(3));
    snprintf(key, sizeof key, "ref-%s", ref_ids[k]);
    draw_icon(cut_left(&r, dp(18)), key, 14, on && !unseen ? REFS_COLOR : theme.muted);
    cut_left(&r, dp(6));
    snprintf(key, sizeof key, "refs.%s", ref_ids[k]);
    draw_text(r, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, on && !unseen ? theme.text : theme.muted, tr(key));
    if (a.pressed) show_refs(layer, marks ^ 1 << k);
}

/* What ties a layer, or, with 0, only guides and the canvas. */
static void ties_folder(const Canvas *c, u32 layer, int depth, Rect r)
{
    bool open = fold_is_open(layer, FOLD_TIES);
    char s[16];
    Act a = ui_act(ui_id("folder", (int)(layer * FOLDS + FOLD_TIES)), r);
    if (a.hot) draw_rect(r, dp(3), theme.raised);
    cut_left(&r, dp(24) + dp(STEP) * (float)imin(depth, 9));
    draw_icon(cut_left(&r, dp(16)), open ? "chevron" : "chevron-right", 11, theme.muted);
    draw_icon(cut_left(&r, dp(18)), "relations", 14, theme.muted);
    cut_left(&r, dp(6));
    snprintf(s, sizeof s, "%d", ties_of(c, layer));
    draw_text(cut_right(&r, dp(24)), ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
    draw_text(r, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, tr("relations"));
    if (a.pressed) fold_set(layer, FOLD_TIES, !open);
}

static void one_tie(const Canvas *c, int i, u32 layer, int depth, Rect r)
{
    Rect t = r;
    cut_left(&t, dp(24) + dp(STEP) * (float)imin(depth + 1, 10) + dp(3));
    tie_row(project_current(), c, &c->relation.v[i], layer, r, t);
}

static void layer_row(const Canvas *c, const Nested *n, const Layer *l, Rect r)
{
    bool on = l == canvas_layer(c);
    Act a;
    Rect t = begin(n, r, l->hidden, l->veiled, &a), pic = rect_inset(cut_left(&t, dp(ROW + 10)), dp(3));
    thumb_draw(pic, l->id, &l->store->thumb, c->w, c->h, 0);
    Rect mask = { 0 };
    if (l->mask) {
        mask = rect_inset(cut_left(&t, dp(ROW + 2)), dp(3));
        thumb_draw(mask, l->id | 1u << 31, &l->mask->thumb, c->w, c->h, 0xFF000000);
        if (l->mask_off) draw_rect(mask, 0, (theme.window & 0xFFFFFF) | 0xB0000000);
        if (on) {                       /* what the brush paints on */
            Rect s = l->on_mask ? mask : pic;
            draw_rect((Rect){ s.x0 + dp(6), r.y1 - dp(2), s.x1 - dp(6), r.y1 }, 0, theme.accent);
        }
    }
    cut_left(&t, dp(8));
    cut_right(&t, dp(4));
    if (layer_still(l)) draw_icon(cut_right(&t, dp(16)), "lock", 12, theme.muted);
    Rect fold = cut_right(&t, dp(18));
    draw_icon(fold, fold_is_open(l->id, FOLD_LAYER) ? "chevron" : "chevron-right", 11, ui_over(fold) ? theme.text : theme.muted);
    if (l->marks) draw_icon(cut_right(&t, dp(16)), "refs", 12, layer_unseen(l) ? theme.muted : REFS_COLOR);
    if (fx_of(c, l)) draw_icon(cut_right(&t, dp(16)), "effects", 12, theme.muted);
    if (c->relation.n && ties_of(c, l->id)) draw_icon(cut_right(&t, dp(16)), "relations", 12, theme.muted);
    if (l->follow || l->twins) draw_icon(cut_right(&t, dp(16)), "link", 12, theme.muted);
    if (l->live.of) draw_icon(cut_right(&t, dp(16)), "live", 12, theme.muted);
    if (l->origin) draw_icon(cut_right(&t, dp(16)), l->origin->kind == ORIGIN_TEXT ? "font" : l->origin->kind == ORIGIN_SHAPE ? "pen" : "picture", 12, theme.muted);
    if (l->keep_alpha) draw_icon(cut_right(&t, dp(16)), "keep-alpha", 12, theme.muted);
    char detail[96], key[40];
    u32 color = layer_unseen(l) ? theme.muted : theme.text;
    bool plain = l->blend == BLEND_NORMAL && l->opacity == 100;
    Rect top = t;
    if (!plain && list.renaming != l->id) {
        float cy = floorf((t.y0 + t.y1) / 2);
        top = (Rect){ t.x0, cy - dp(14), t.x1, cy + dp(1) };
        snprintf(key, sizeof key, "blend.%s", blend_ids[l->blend]);
        snprintf(detail, sizeof detail, "%s  \xC2\xB7  %d %%", tr(key), l->opacity);
        draw_text((Rect){ t.x0, cy, t.x1, cy + dp(14) }, ALIGN_LEFT, FONT_REGULAR, 10, theme.muted, detail);
    }
    name_of(l->id, top, l->name, l->name, color, on);
    bool on_mask = l->mask && ui_over(mask);
    if (a.pressed && ui_over(fold)) {
        fold_set(l->id, FOLD_LAYER, !fold_is_open(l->id, FOLD_LAYER));
        list.held = 0;
    }
    else if (l->mask && a.pressed && (on_mask || ui_over(pic))) {
        if (!on) edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = l->id });
        if (on_mask && in.shift) edit_do((Edit){ .kind = EDIT_LAYER_MASK_OFF, .layer = l->id, .a = !l->mask_off });
        else edit_do((Edit){ .kind = EDIT_LAYER_ON_MASK, .layer = l->id, .a = on_mask });
        choose(c, l->id, a);
    }
    else if (a.pressed && a.twice) list_rename(&list, l->id, l->name);
    else choose(c, l->id, a);
    if (a.menu) command_menu("layer", (Rect){ in.x, in.y, in.x, in.y });
}

static void set_paper(void *u)
{
    int k = (int)(intptr_t)u;
    edit_do((Edit){ .kind = EDIT_CANVAS_PAPER, .a = (int)(k == 0 ? 0 : k == 1 ? 0xFFFFFFFFu : k == 2 ? 0xFF000000u : color_rgb()) });
}

static void paper_row(const Canvas *c, Rect r)
{
    static const char *const keys[] = { "paper.none", "paper.white", "paper.black", "paper.color" };
    Act a = ui_act(ui_id("paper", 0), r);
    if (a.hot) draw_rect(r, dp(3), theme.raised);
    Rect t = r;
    cut_left(&t, dp(24));
    cut_right(&t, dp(4));
    Rect fold = cut_right(&t, dp(18));
    draw_icon(fold, fold_is_open(0, FOLD_LAYER) ? "chevron" : "chevron-right", 11, ui_over(fold) ? theme.text : theme.muted);
    if (c->marks) draw_icon(cut_right(&t, dp(16)), "refs", 12, REFS_COLOR);
    Rect pic = rect_inset(cut_left(&t, dp(ROW + 10)), dp(7));
    if (c->paper) draw_rect(pic, dp(2), c->paper); else draw_checker(pic, dp(4));
    cut_left(&t, dp(8));
    draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("paper"));
    if (a.clicked && ui_over(fold)) { fold_set(0, FOLD_LAYER, !fold_is_open(0, FOLD_LAYER)); return; }
    if (!a.clicked) return;
    MenuItem m[COUNT(keys)] = { 0 };
    for (int i = 0; i < COUNT(keys); i++) {
        str_copy(m[i].label, sizeof m[i].label, tr(keys[i]));
        m[i].run = set_paper;
        m[i].user = (void *)(intptr_t)i;
    }
    menu_open(m, COUNT(keys), r);
}

static void foot(Rect r, const Canvas *c)
{
    static const struct { const char *icon, *command; } b[] = {
        { "plus", "layer.add" }, { "copy", "layer.copy" }, { "mask", "mask.show" }, { "merge", "layer.merge" }, { "clear", "layer.clear" }, { "group-new", "group.add" }, { "effects", "fx.add" },
    };
    for (int i = 0; i < COUNT(b); i++) {
        Rect at = cut_left(&r, dp(26));
        if (small_button(ui_id("do", i), at, b[i].icon, tr(i == 2 ? "layer.mask" : b[i].command), i == 2 ? !canvas_layer(c)->mask : i != 3 || c->active > 0)) { if (i == COUNT(b) - 1) command_menu(b[i].command, at); else command_run(b[i].command); }
    }
    int fx = fx_picked(c);
    if (small_button(ui_id("delete", 0), cut_right(&r, dp(26)), "trash", tr(fx >= 0 ? "fx.delete" : "nest.delete"), fx >= 0 || c->layer.n > 1 || picks_count() > 1 || !picks_has(canvas_layer(c)->id))) { if (fx >= 0) fx_remove(c, canvas_layer(c)->id, fx); else picks_delete(); }
}

/* ---- the list ---- */

/* Which one of the tree, and where it is from the top of the list. layer: its place, if it is one; fx: 0 or more, which
   of its effects, or one of the others. The folders and the effects have the place of their layer in `at`. */
enum { ITSELF = -1, THE_GUIDES = -2, THE_EFFECTS = -3, THE_REFS = -4, THE_TIES = -5, ONE_REF = -20, ONE_TIE = -100 };     /* ONE_REF: and up from it, each kind of them; ONE_TIE: and down, each one of the canvas */
typedef struct { int at, fx, layer; float y, h; } Row;
static VEC(Row) rows;

static float low(int i, int fx, int layer, float y) { vec_push(&rows, ((Row){ i, fx, layer, y, dp(LOW) })); return y + dp(LOW) + dp(1); }

/* Those that are not in anything closed. */
static float lay_out(const Canvas *c)
{
    float y = 0;
    int layer = c->layer.n;             /* they go in the same order in both */
    rows.n = 0;
    for (int i = 0; i < c->tree.n; i++) {
        const Nested *n = &c->tree.v[i];
        float h = dp(n->kind == NEST_LAYER ? ROW : LOW);
        int g = n->kind == NEST_GROUP ? canvas_find_group(c, n->id) : -1;
        if (n->kind == NEST_LAYER) layer--;
        vec_push(&rows, ((Row){ i, ITSELF, layer, y, h }));
        y += h + dp(1);
        if (n->kind == NEST_LAYER) {
            bool open = fold_is_open(n->id, FOLD_LAYER);
            const Effects *e = open ? fx_of(c, &c->layer.v[layer]) : NULL;
            if (e) y = low(i, THE_EFFECTS, layer, y);
            /* the last one done is over the others */
            for (int k = e && fold_is_open(n->id, FOLD_EFFECTS) ? e->n - 1 : -1; k >= 0; k--) y = low(i, k, layer, y);
            if (open) y = low(i, THE_REFS, layer, y);
            for (int k = 0; k < REF_GROUPS && open && fold_is_open(n->id, FOLD_REFS); k++) y = low(i, ONE_REF + k, layer, y);
            if (open && ties_of(c, n->id)) {
                y = low(i, THE_TIES, layer, y);
                for (int k = 0; k < c->relation.n && fold_is_open(n->id, FOLD_TIES); k++) if (tie_touches(c, &c->relation.v[k], n->id)) y = low(i, ONE_TIE - k, layer, y);
            }
            int end = nest_end(c, i);
            if (open && end > i + 1) y = low(i, THE_GUIDES, layer, y);
            if (!open || !fold_is_open(n->id, FOLD_GUIDES)) i = end - 1;
        }
        if (g >= 0 && c->group.v[g].folded) i = nest_end(c, i) - 1;
    }
    return y;
}

/* The one that is `depth` deep and has that one in it. */
static int holder(const Canvas *c, int i, int depth)
{
    while (i >= 0 && c->tree.v[i].depth > depth) i = nest_find(c, c->tree.v[i].up);
    return i;
}

static bool only_guides(const Canvas *c)
{
    for (int i = 0; i < c->guide.n; i++) if (list.held == c->guide.v[i].id) return true;
    return false;
}

/* The list goes on by itself while something is held near an end of it. True once it is dropped on it. */
static bool let_go(Rect view)
{
    ui_set_cursor(CURSOR_MOVE);
    /* near an end of what is seen, the list goes on */
    float past = in.y < view.y0 + dp(20) ? in.y - view.y0 - dp(20) : in.y > view.y1 - dp(20) ? in.y - view.y1 + dp(20) : 0;
    if (past != 0 && in.down[MOUSE_LEFT]) { scroll.y += past * .4f; ui_wake_after(.015); }
    if (in.down[MOUSE_LEFT]) return false;
    list.dragging = false;
    ui_dirty_all();
    return rect_has((Rect){ view.x0, view.y0 - dp(40), view.x1, view.y1 + dp(40) }, in.x, in.y);
}

/* Where what is dragged would go: into the group or the layer that is under the pointer, or between two
   rows; between the end of a group and what follows, as far in as the pointer is. */
static void drop(const Canvas *c, Rect all, Rect view)
{
    bool guides = only_guides(c), into = false;
    float y = in.y - all.y0;
    int gap = 0, up = -1;
    u32 before = 0;
    while (gap < rows.n && y > rows.v[gap].y + rows.v[gap].h / 2) gap++;
    while (gap < rows.n && rows.v[gap].fx != ITSELF) gap++;     /* not among the effects of a layer: after them */
    for (int i = 0; i < rows.n && !into; i++) {
        const Row *w = &rows.v[i];
        const Nested *n = &c->tree.v[w->at];
        float edge = guides ? .12f : .28f;
        if (w->fx >= 0 || w->fx < THE_GUIDES || n->kind == NEST_GUIDE || (n->kind == NEST_LAYER && !guides) || y < w->y + w->h * edge || y > w->y + w->h * (1 - edge)) continue;
        into = true;
        up = w->at;
        draw_rect((Rect){ all.x0, all.y0 + w->y, all.x1, all.y0 + w->y + w->h }, dp(3), color_alpha(theme.accent, .25f));
    }
    if (!into) {
        const Nested *next = gap < rows.n ? &c->tree.v[rows.v[gap].at] : NULL, *over = gap ? &c->tree.v[rows.v[gap - 1].at] : NULL;
        int least = next ? next->depth : 0, most = over ? over->depth : 0, wanted = (int)((in.x - all.x0 - dp(24)) / dp(STEP));
        int g = over && over->kind == NEST_GROUP ? canvas_find_group(c, over->id) : -1;
        if (g >= 0 && !c->group.v[g].folded) most++;
        int depth = iclamp(wanted, least, imax(least, most));
        for (;; depth--) {
            up = depth == least && next ? nest_find(c, next->up) : gap ? holder(c, rows.v[gap - 1].at, depth - 1) : -1;
            if (up < 0 || c->tree.v[up].kind == NEST_GROUP || guides) break;
            if (depth <= least) {       /* not among the guides of a layer: after them */
                int e = nest_end(c, up);
                next = e < c->tree.n && c->tree.v[e].up == c->tree.v[up].up ? &c->tree.v[e] : NULL;
                up = nest_find(c, c->tree.v[up].up);
                least = depth = next ? next->depth : depth - 1;
                break;
            }
        }
        if (depth == least && next) before = next->id;
        float at = floorf(all.y0 + (gap < rows.n ? rows.v[gap].y : rows.n ? rows.v[rows.n - 1].y + rows.v[rows.n - 1].h + dp(1) : 0) - dp(1.5f));
        draw_rect((Rect){ all.x0 + dp(24) + dp(STEP) * (float)imax(0, depth), at, all.x1, at + dp(2) }, 0, theme.accent);
    }
    if (let_go(view)) { if (!picks_has(list.held)) picks_choose(c, list.held, PICK_ONE); picks_move(up >= 0 ? c->tree.v[up].id : 0, before); }
}

/* An effect goes over another one of any layer, or over all of them when it is dropped on the layer. */
static void drop_fx(const Canvas *c, Rect all, Rect view)
{
    int from = -1, i = 0, to = -1, at = 0;
    float y = in.y - all.y0;
    for (int k = 0; k < rows.n; k++) if (rows.v[k].fx >= 0 && fx_item(c->layer.v[rows.v[k].layer].id, rows.v[k].fx) == list.held) { from = rows.v[k].layer; i = rows.v[k].fx; }
    for (int k = 0; k < rows.n && from >= 0; k++) {
        const Row *w = &rows.v[k];
        if (c->tree.v[w->at].kind != NEST_LAYER || w->fx == THE_GUIDES || y < w->y || y > w->y + w->h + dp(1)) continue;
        Rect r = { all.x0, all.y0 + w->y, all.x1, all.y0 + w->y + w->h };
        const Effects *e = fx_of(c, &c->layer.v[w->layer]);
        bool over = y < w->y + w->h / 2;
        to = w->layer;
        at = w->fx < 0 ? e ? e->n : 0 : w->fx + over;
        if (w->fx < 0) draw_rect(r, dp(3), color_alpha(theme.accent, .25f));
        else { float line = floorf((over ? r.y0 : r.y1 + dp(1)) - dp(1.5f)); draw_rect((Rect){ r.x0 + dp(24) + dp(STEP) * (float)(c->tree.v[w->at].depth + 2), line, r.x1, line + dp(2) }, 0, theme.accent); }
    }
    if (let_go(view) && to >= 0) fx_move(c, c->layer.v[from].id, i, c->layer.v[to].id, at, in.alt);
}

static void draw(Rect r, void *user)
{
    (void)user;
    const Canvas *c = project_canvas();
    if (!c) { draw_text(r, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("project.none")); return; }
    picks_tidy(c);
    folds_follow(c);
    r = rect_inset(r, dp(6));
    mixing(&r, canvas_layer(c));
    foot(cut_bottom(&r, dp(24)), c);
    cut_bottom(&r, dp(4));
    Rect view = r, b = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float high = lay_out(c), top = b.y0;
    for (int i = 0; i < rows.n; i++) {
        Rect s = { b.x0, top + rows.v[i].y, b.x1, top + rows.v[i].y + rows.v[i].h };
        const Nested *n = &c->tree.v[rows.v[i].at];
        if (s.y0 > view.y1) break;
        if (s.y1 < view.y0) continue;           /* those out of view are not even laid out */
        const Layer *l = n->kind == NEST_LAYER ? &c->layer.v[rows.v[i].layer] : NULL;
        if (rows.v[i].fx >= 0) { if (fx_of(c, l) && rows.v[i].fx < fx_of(c, l)->n) fx_row(c, l, rows.v[i].fx, n->depth, s); }
        else if (rows.v[i].fx == THE_REFS) refs_folder(l->id, l->marks, layer_unseen(l), n->depth, s);
        else if (rows.v[i].fx == THE_TIES) ties_folder(c, l->id, n->depth + 1, s);
        else if (rows.v[i].fx <= ONE_TIE) { if (ONE_TIE - rows.v[i].fx < c->relation.n) one_tie(c, ONE_TIE - rows.v[i].fx, l->id, n->depth + 1, s); }
        else if (rows.v[i].fx < THE_REFS) ref_row(l->id, l->marks, layer_unseen(l), rows.v[i].fx - ONE_REF, n->depth, s);
        else if (rows.v[i].fx != ITSELF) folder_row(c, l, rows.v[i].at, rows.v[i].fx == THE_GUIDES ? FOLD_GUIDES : FOLD_EFFECTS, s);
        else if (l) layer_row(c, n, l, s);
        else if (n->kind == NEST_GUIDE) guide_row(c, n, s);
        else group_row(c, n, s);
    }
    if (list.dragging) (list.held >> 31 ? drop_fx : drop)(c, (Rect){ b.x0, top, b.x1, top + high }, view);
    b.y0 += high;
    if (ties_of(c, 0)) {
        ties_folder(c, 0, 0, cut_top(&b, dp(LOW)));
        cut_top(&b, dp(1));
        for (int k = 0; k < c->relation.n && fold_is_open(0, FOLD_TIES); k++) if (tie_touches(c, &c->relation.v[k], 0)) { one_tie(c, k, 0, 0, cut_top(&b, dp(LOW))); cut_top(&b, dp(1)); }
    }
    paper_row(c, cut_top(&b, dp(ROW)));
    if (fold_is_open(0, FOLD_LAYER)) {
        cut_top(&b, dp(1));
        refs_folder(0, c->marks, false, 0, cut_top(&b, dp(LOW)));
        for (int k = 0; k < REF_GROUPS && fold_is_open(0, FOLD_REFS); k++) { cut_top(&b, dp(1)); ref_row(0, c->marks, false, k, 0, cut_top(&b, dp(LOW))); }
    }
    scroll_end(ui_id("scroll", 0), view, &scroll, b.y0 - top);
}

static void visible(bool on) { if (!on) thumbs_rest(true); }

void panel_layers_register(void)
{
    panel_add(&(Panel){ .id = "layers", .works = true, .title = "panel.layers", .icon = "layers", .home = HOME_RIGHT, .size = 256, .draw = draw, .visible = visible });
}
