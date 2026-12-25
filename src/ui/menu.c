#include "ui/menu.h"
#include "platform/win.h"

#define VIEW 0x3E9Fu
#define SHIELD 0x3EA0u
#define ROW 24.f
#define GAP 7.f
#define MOST 64

/* The menu, and the one that opens beside one of its rows. */
typedef struct { VEC(MenuItem) item; Rect box; int current; bool icons; } Level;

static Level level[2];
static bool open;
static int beside = -1;         /* the row of the first whose menu is the second */
static Rect anchor, pass;
static int (*filler)(const char *, MenuItem *, int);

static void put(Level *l, const MenuItem *list, int n)
{
    l->item.n = 0;
    l->icons = false;
    l->current = -1;
    for (int i = 0; i < n; i++) {
        vec_push(&l->item, list[i]);
        l->icons |= list[i].icon[0] || list[i].checked;
    }
}

void menu_open(const MenuItem *list, int n, Rect a)
{
    put(&level[0], list, n);
    beside = -1;
    anchor = a;
    open = n > 0;
    ui_dirty_all();
}

void menu_close(void)
{
    if (!open) return;
    open = false;
    beside = -1;
    ui_dirty_all();
}

bool menu_is_open(void) { return open; }
void menu_set_passthrough(Rect r) { pass = r; }
void menu_set_filler(int (*fill)(const char *, MenuItem *, int)) { filler = fill; }

static void unfold(int i)
{
    if (beside == i) return;
    beside = -1;
    if (i >= 0 && filler) {
        static MenuItem sub[MOST];
        int n = filler(level[0].item.v[i].sub, sub, MOST);
        put(&level[1], sub, n);
        if (n) beside = i;
    }
    ui_dirty_all();
}

static void choose(int k, int i)
{
    if (i < 0 || i >= level[k].item.n || level[k].item.v[i].disabled) return;
    MenuItem m = level[k].item.v[i];
    if (m.sub[0]) { unfold(i); return; }
    menu_close();
    m.run(m.user);
}

static void keys(void)
{
    int k = beside >= 0 && level[1].current >= 0;
    Level *l = &level[k];
    int step = ui_key_hit(VK_DOWN) ? 1 : ui_key_hit(VK_UP) ? -1 : 0;
    if (step)
        for (int t = 0; t < l->item.n; t++) {
            l->current = (l->current + step + l->item.n + (l->current < 0 && step < 0)) % l->item.n;
            if (!l->item.v[l->current].disabled) break;
        }
    if (step && !k) unfold(-1);
    if (!k && ui_key_hit(VK_RIGHT) && l->current >= 0 && l->item.v[l->current].sub[0]) { unfold(l->current); level[1].current = 0; }
    if (k && ui_key_hit(VK_LEFT)) unfold(-1);
    if (ui_key_hit(VK_ESCAPE)) menu_close();
    if (ui_key_hit(VK_RETURN)) choose(k, l->current);
}

static bool rows(int k, bool moved)
{
    Level *l = &level[k];
    draw_shadow(l->box, dp(5), dp(16));
    draw_rect(l->box, dp(5), theme.popup);
    Rect c = rect_inset(l->box, dp(4));
    int hit = -1;
    for (int i = 0; i < l->item.n; i++) {
        const MenuItem *m = &l->item.v[i];
        if (i && m->group != l->item.v[i - 1].group) cut_top(&c, dp(GAP));
        Rect row = cut_top(&c, dp(ROW));
        Act a = ui_act(ui_id("item", i + k * MOST), row);
        if (a.hot && moved) {
            l->current = i;
            if (!k) { level[1].current = -1; unfold(m->sub[0] && !m->disabled ? i : -1); }
        }
        if (a.clicked) hit = i;             /* never with the right one: who presses it again wants the menu, not what is under it */
        if ((l->current == i || (!k && beside == i)) && !m->disabled) draw_rect(row, dp(3), theme.hover);
        u32 fg = m->disabled ? color_alpha(theme.muted, .5f) : theme.text;
        Rect t = row;
        t.x0 += dp(6);
        t.x1 -= dp(8);
        if (l->icons) draw_icon(cut_left(&t, dp(22)), m->checked ? "check" : m->icon, 14, m->checked ? theme.accent : theme.muted);
        if (m->sub[0]) draw_icon((Rect){ t.x1 - dp(12), t.y0, t.x1 + dp(2), t.y1 }, "chevron-right", 11, fg);
        draw_text(t, ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, color_alpha(theme.muted, m->disabled ? .5f : 1), m->keys);
        draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, fg, m->label);
    }
    if (hit < 0) return false;
    choose(k, hit);
    return true;
}

static void view(Rect r, void *user)
{
    (void)r;
    (void)user;
    static float mx, my;
    bool moved = in.x != mx || in.y != my;
    mx = in.x;
    my = in.y;
    bool in_box = rect_has(level[0].box, in.x, in.y) || (beside >= 0 && rect_has(level[1].box, in.x, in.y));
    if ((in.pressed[0] || in.pressed[1] || in.pressed[2]) && !in_box && !rect_has(pass, in.x, in.y)) { menu_close(); return; }
    if (rows(0, moved) || !open) return;
    if (beside >= 0 && rows(1, moved)) return;
    keys();
}

/* Under the menu and over all the rest: it keeps the clicks from the other views. */
static void shield(Rect r, void *user)
{
    (void)user;
    if (ui_over(r) && (in.pressed[0] || in.pressed[1] || in.pressed[2])) menu_close();
}

static void measure(const Level *l, float least, float *w, float *h)
{
    *w = 0;
    *h = dp(8);
    for (int i = 0; i < l->item.n; i++) {
        const MenuItem *m = &l->item.v[i];
        float k = m->keys[0] ? text_dp(FONT_REGULAR, TEXT_SMALL, m->keys) + dp(28) : m->sub[0] ? dp(24) : 0;
        *w = fmax2(*w, text_dp(FONT_REGULAR, TEXT_BODY, m->label) + k);
        *h += dp(ROW) + (i && m->group != l->item.v[i - 1].group ? dp(GAP) : 0);
    }
    *w = fmax2(*w + dp(8 + 14) + (l->icons ? dp(22) : 0), least);
}

static float row_top(const Level *l, int i)
{
    float y = l->box.y0;
    for (int k = 1; k <= i; k++) y += dp(ROW) + (l->item.v[k].group != l->item.v[k - 1].group ? dp(GAP) : 0);
    return y;
}

void menu_layout(void)
{
    if (!open) return;
    float w, h;
    Rect win = ui_window();
    measure(&level[0], fmax2(dp(150), rect_w(anchor)), &w, &h);
    bool point = rect_empty(anchor);        /* where the mouse is: it stays out of the menu, at whichever side there is room */
    float x = anchor.x0 + (point ? 1 : 0), y = anchor.y1 + (point ? 1 : dp(2));
    if (point && x + w > win.x1 - dp(4) && anchor.x0 - w >= dp(4)) x = anchor.x0 - w;
    if (y + h > win.y1 - dp(4)) y = !point ? fmax2(dp(4), anchor.y0 - h - dp(4)) : anchor.y0 - h >= dp(4) ? anchor.y0 - h : fmax2(dp(4), win.y1 - h - dp(4));
    x = fclamp(x, dp(4), fmax2(dp(4), win.x1 - w - dp(4)));
    level[0].box = rect_round(rect(x, y, w, h));
    Rect all = level[0].box;
    if (beside >= 0) {
        measure(&level[1], dp(130), &w, &h);
        x = all.x1 + dp(2);
        if (x + w > win.x1 - dp(4)) x = all.x0 - w - dp(2);
        y = fclamp(row_top(&level[0], beside), dp(4), fmax2(dp(4), win.y1 - h - dp(4)));
        level[1].box = rect_round(rect(x, y, w, h));
        all = rect_or(all, level[1].box);
    }
    Rect below = win;
    if (!rect_empty(pass)) below.y0 = pass.y1;
    ui_view(SHIELD, below, shield, NULL);
    ui_view(VIEW, rect_inset(all, -dp(16)), view, NULL);
    ui_view_shadow(dp(16));
}