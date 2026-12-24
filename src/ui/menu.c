#include "ui/menu.h"
#include "platform/win.h"

#define VIEW 0x3E9Fu
#define SHIELD 0x3EA0u
#define ROW 24.f
#define GAP 7.f

static VEC(MenuItem) items;
static bool open, icons;
static Rect anchor, box, pass;
static int current;

void menu_open(const MenuItem *list, int n, Rect a)
{
    items.n = 0;
    icons = false;
    for (int i = 0; i < n; i++) {
        vec_push(&items, list[i]);
        icons |= list[i].icon[0] || list[i].checked;
    }
    anchor = a;
    current = -1;
    open = n > 0;
    ui_dirty_all();
}

void menu_close(void)
{
    if (!open) return;
    open = false;
    ui_dirty_all();
}

bool menu_is_open(void) { return open; }
void menu_set_passthrough(Rect r) { pass = r; }

static void choose(int i)
{
    if (i < 0 || i >= items.n || items.v[i].disabled) return;
    MenuItem m = items.v[i];
    menu_close();
    m.run(m.user);
}

static void keys(void)
{
    int step = ui_key_hit(VK_DOWN) ? 1 : ui_key_hit(VK_UP) ? -1 : 0;
    if (step)
        for (int k = 0; k < items.n; k++) {
            current = (current + step + items.n + (current < 0 && step < 0)) % items.n;
            if (!items.v[current].disabled) break;
        }
    if (ui_key_hit(VK_ESCAPE)) menu_close();
    if (ui_key_hit(VK_RETURN)) choose(current);
}

static void view(Rect r, void *user)
{
    (void)user;
    draw_shadow(box, dp(5), dp(16));
    draw_rect(box, dp(5), theme.popup);
    static float mx, my;
    bool moved = in.x != mx || in.y != my;
    mx = in.x;
    my = in.y;
    Rect c = rect_inset(box, dp(4));
    int hit = -1;
    for (int i = 0; i < items.n; i++) {
        const MenuItem *m = &items.v[i];
        if (i && m->group != items.v[i - 1].group) cut_top(&c, dp(GAP));
        Rect row = cut_top(&c, dp(ROW));
        Act a = ui_act(ui_id("item", i), row);
        if (a.hot && moved) current = i;
        if (a.clicked || (ui_over(row) && in.released[MOUSE_RIGHT])) hit = i;
        if (current == i && !m->disabled) draw_rect(row, dp(3), theme.hover);
        u32 fg = m->disabled ? color_alpha(theme.muted, .5f) : theme.text;
        Rect t = row;
        t.x0 += dp(6);
        t.x1 -= dp(8);
        if (icons) draw_icon(cut_left(&t, dp(22)), m->checked ? "check" : m->icon, 14, m->checked ? theme.accent : theme.muted);
        draw_text(t, ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, color_alpha(theme.muted, m->disabled ? .5f : 1), m->keys);
        draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, fg, m->label);
    }
    keys();
    if (hit >= 0) choose(hit);
    else if ((in.pressed[0] || in.pressed[1] || in.pressed[2]) && !rect_has(box, in.x, in.y) && !rect_has(pass, in.x, in.y)) menu_close();
    (void)r;
}

/* Under the menu and over all the rest: it keeps the clicks from the other views. */
static void shield(Rect r, void *user)
{
    (void)user;
    if (ui_over(r) && (in.pressed[0] || in.pressed[1] || in.pressed[2])) menu_close();
}

void menu_layout(void)
{
    if (!open) return;
    float w = 0, h = dp(8);
    for (int i = 0; i < items.n; i++) {
        const MenuItem *m = &items.v[i];
        float k = m->keys[0] ? text_dp(FONT_REGULAR, TEXT_SMALL, m->keys) + dp(28) : 0;
        w = fmax2(w, text_dp(FONT_REGULAR, TEXT_BODY, m->label) + k);
        h += dp(ROW) + (i && m->group != items.v[i - 1].group ? dp(GAP) : 0);
    }
    Rect win = ui_window();
    w += dp(8 + 14) + (icons ? dp(22) : 0);
    w = fmax2(w, fmax2(dp(150), rect_w(anchor)));
    float x = anchor.x0, y = anchor.y1 + (rect_empty(anchor) ? 0 : dp(2));
    if (y + h > win.y1 - dp(4)) y = fmax2(dp(4), rect_empty(anchor) ? win.y1 - h - dp(4) : anchor.y0 - h - dp(4));
    x = fclamp(x, dp(4), fmax2(dp(4), win.x1 - w - dp(4)));
    box = rect_round(rect(x, y, w, h));
    Rect below = win;
    if (!rect_empty(pass)) below.y0 = pass.y1;
    ui_view(SHIELD, below, shield, NULL);
    ui_view(VIEW, rect_inset(box, -dp(16)), view, NULL);
}
