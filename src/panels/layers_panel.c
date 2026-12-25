/* The layers of the active canvas, the top one first. */
#include "app/commands.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "panels/thumbs.h"
#include "tools/color.h"
#include "ui/list.h"
#include "ui/menu.h"
#include "ui/widgets.h"

#define ROW 34.f

static Scroll scroll;
static List list;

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
    Rect marks = cut_right(&row, dp(ROW_H * 2 + 2));
    cut_right(&row, dp(ROW_GAP));
    if (dropdown(ui_id("blend", 0), row, names, BLEND_COUNT, groups, &blend)) edit_do((Edit){ .kind = EDIT_LAYER_BLEND, .a = blend });
    if (icon_button(ui_id("alpha", 0), cut_left(&marks, dp(ROW_H)), "keep-alpha", tr("layer.keep.alpha"), l->keep_alpha))
        edit_do((Edit){ .kind = EDIT_LAYER_KEEP_ALPHA, .a = !l->keep_alpha });
    if (icon_button(ui_id("lock", 0), cut_right(&marks, dp(ROW_H)), l->locked ? "lock" : "unlock", tr("layer.lock"), l->locked))
        edit_do((Edit){ .kind = EDIT_LAYER_LOCKED, .a = !l->locked });
    cut_top(c, dp(ROW_GAP));
    /* while it is dragged the slider goes ahead of the project */
    static double opacity;
    static u32 of, gesture;
    if (of != l->id || gesture != ui_gesture() || !in.down[MOUSE_LEFT]) opacity = l->opacity;
    if (slider(ui_id("opacity", 0), cut_top(c, dp(ROW_H)), tr("layer.opacity"), &opacity, 0, 100, 1, " %")) {
        of = l->id;
        gesture = ui_gesture();
        edit_do((Edit){ .kind = EDIT_LAYER_OPACITY, .a = (int)opacity, .gesture = gesture });
    }
    cut_top(c, dp(ROW_GAP + 2));
}

static void row(const Canvas *c, int i, Rect r)
{
    const Layer *l = &c->layer.v[i];
    bool on = i == c->active;
    Rect hit = r, eye = cut_left(&hit, dp(24));
    Act a = list_row(&list, l->id, r, hit, on);
    if (small_button(ui_id("eye", (int)l->id), eye, l->hidden ? "eye-off" : "eye", tr("layer.show"), true))
        edit_do((Edit){ .kind = EDIT_LAYER_HIDDEN, .layer = l->id, .a = !l->hidden });
    Rect t = hit, pic = rect_inset(cut_left(&t, dp(ROW + 10)), dp(3));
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
    if (l->locked) draw_icon(cut_right(&t, dp(16)), "lock", 12, theme.muted);
    if (l->fx) draw_icon(cut_right(&t, dp(16)), "effects", 12, theme.muted);
    if (l->follow || l->twins) draw_icon(cut_right(&t, dp(16)), "link", 12, theme.muted);
    if (l->live.of) draw_icon(cut_right(&t, dp(16)), "live", 12, theme.muted);
    if (l->origin) draw_icon(cut_right(&t, dp(16)), l->origin->kind == ORIGIN_TEXT ? "font" : "picture", 12, theme.muted);
    if (l->keep_alpha) draw_icon(cut_right(&t, dp(16)), "keep-alpha", 12, theme.muted);
    char name[64], detail[96], key[40];
    str_copy(name, sizeof name, l->name);
    u32 color = l->hidden ? theme.muted : theme.text;
    bool plain = l->blend == BLEND_NORMAL && l->opacity == 100;
    Rect top = t;
    if (!plain && list.renaming != l->id) {
        float cy = floorf((t.y0 + t.y1) / 2);
        top = (Rect){ t.x0, cy - dp(14), t.x1, cy + dp(1) };
        snprintf(key, sizeof key, "blend.%s", blend_ids[l->blend]);
        snprintf(detail, sizeof detail, "%s  \xC2\xB7  %d %%", tr(key), l->opacity);
        draw_text((Rect){ t.x0, cy, t.x1, cy + dp(14) }, ALIGN_LEFT, FONT_REGULAR, 10, theme.muted, detail);
    }
    if (list_name(&list, l->id, top, name, sizeof name, color, on)) {
        Edit e = { .kind = EDIT_LAYER_NAME, .layer = l->id };
        str_copy(e.text, sizeof e.text, name);
        edit_do(e);
    }
    bool on_mask = l->mask && ui_over(mask);
    if (l->mask && a.pressed && (on_mask || ui_over(pic))) {
        if (!on) edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = l->id });
        if (on_mask && in.shift) edit_do((Edit){ .kind = EDIT_LAYER_MASK_OFF, .layer = l->id, .a = !l->mask_off });
        else edit_do((Edit){ .kind = EDIT_LAYER_ON_MASK, .layer = l->id, .a = on_mask });
    }
    else if (a.pressed && a.twice) list_rename(&list, l->id, l->name);
    else if ((a.pressed || a.menu) && !on) edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = l->id });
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
    Rect pic = rect_inset(cut_left(&t, dp(ROW + 10)), dp(7));
    if (c->paper) draw_rect(pic, dp(2), c->paper); else draw_checker(pic, dp(4));
    cut_left(&t, dp(8));
    draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("paper"));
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
        { "plus", "layer.add" }, { "copy", "layer.copy" }, { "mask", "mask.show" }, { "merge", "layer.merge" }, { "clear", "layer.clear" },
    };
    for (int i = 0; i < COUNT(b); i++) {
        if (small_button(ui_id("do", i), cut_left(&r, dp(26)), b[i].icon, tr(i == 2 ? "layer.mask" : b[i].command), i == 2 ? !canvas_layer(c)->mask : i != 3 || c->active > 0)) command_run(b[i].command);
    }
    if (small_button(ui_id("delete", 0), cut_right(&r, dp(26)), "trash", tr("layer.delete"), c->layer.n > 1)) command_run("layer.delete");
}

static void draw(Rect r, void *user)
{
    (void)user;
    const Canvas *c = project_canvas();
    if (!c) { draw_text(r, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("project.none")); return; }
    r = rect_inset(r, dp(6));
    mixing(&r, canvas_layer(c));
    foot(cut_bottom(&r, dp(24)), c);
    cut_bottom(&r, dp(4));
    Rect view = r, b = scroll_begin(ui_id("scroll", 0), view, &scroll), first = b;
    float top = b.y0, step = dp(ROW + 1);
    int n = c->layer.n;
    for (int d = 0; d < n; d++) {
        Rect s = cut_top(&b, dp(ROW));
        cut_top(&b, dp(1));
        /* those out of view are not even laid out */
        if (!rect_empty(rect_and(s, view))) row(c, n - 1 - d, s);
    }
    u32 item;
    int slot;
    if (list_moved(&list, first, step, n, &item, &slot)) {
        int from = n - 1 - canvas_find_layer(c, item);
        if (slot > from) slot--;
        edit_do((Edit){ .kind = EDIT_LAYER_ORDER, .layer = item, .a = n - 1 - slot });
    }
    paper_row(c, cut_top(&b, dp(ROW)));
    scroll_end(ui_id("scroll", 0), view, &scroll, b.y0 - top);
}

static void visible(bool on) { if (!on) thumbs_rest(true); }

void panel_layers_register(void)
{
    panel_add(&(Panel){ .id = "layers", .works = true, .title = "panel.layers", .icon = "layers", .home = HOME_RIGHT, .size = 256, .draw = draw, .visible = visible });
}
