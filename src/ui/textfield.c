/* A text field of one line. Only one can have the keyboard, so there is one state. */
#include "core/str.h"
#include "platform/clipboard.h"
#include "platform/win.h"
#include "ui/widgets.h"

static struct { u32 id; char s[520]; int at, mark; float shift; bool drag; } ed;

static int back(int i) { if (i) do i--; while (i && ((u8)ed.s[i] & 0xC0) == 0x80); return i; }
static int ahead(int i) { if (ed.s[i]) do i++; while (((u8)ed.s[i] & 0xC0) == 0x80); return i; }

static void erase(void)
{
    int a = imin(ed.at, ed.mark), b = imax(ed.at, ed.mark);
    memmove(ed.s + a, ed.s + b, strlen(ed.s + b) + 1);
    ed.at = ed.mark = a;
}

static void insert(const char *t)
{
    erase();
    char clean[520];
    size_t n = 0;
    for (; *t && n + 1 < sizeof clean; t++) if ((u8)*t >= 0x20) clean[n++] = *t;
    clean[n] = 0;
    size_t len = strlen(ed.s);
    if (len + n + 1 > sizeof ed.s) return;
    memmove(ed.s + ed.at + n, ed.s + ed.at, len - (size_t)ed.at + 1);
    memcpy(ed.s + ed.at, clean, n);
    ed.at = ed.mark = ed.at + (int)n;
}

static void copy(void)
{
    int a = imin(ed.at, ed.mark), b = imax(ed.at, ed.mark);
    if (a == b) return;
    char t[520];
    memcpy(t, ed.s + a, (size_t)(b - a));
    t[b - a] = 0;
    clipboard_set(t);
}

static void go(int to) { ed.at = to; if (!in.shift) ed.mark = to; }

static void keys(void)
{
    if (ui_key_hit(VK_LEFT)) go(back(ed.at));
    if (ui_key_hit(VK_RIGHT)) go(ahead(ed.at));
    if (ui_key_hit(VK_HOME)) go(0);
    if (ui_key_hit(VK_END)) go((int)strlen(ed.s));
    if (ui_key_hit(VK_BACK)) { if (ed.at == ed.mark) ed.mark = back(ed.at); erase(); }
    if (ui_key_hit(VK_DELETE)) { if (ed.at == ed.mark) ed.mark = ahead(ed.at); erase(); }
    if (in.ctrl && !in.alt) {
        if (ui_key_hit('A')) { ed.mark = 0; ed.at = (int)strlen(ed.s); }
        if (ui_key_hit('C')) copy();
        if (ui_key_hit('X')) { copy(); erase(); }
        if (ui_key_hit('V')) {
            char *t = clipboard_get();
            if (t) insert(t);
            mem_free(t);
        }
    } else if (in.text[0]) insert(in.text);
    in.text[0] = 0;
}

bool text_field_open(u32 id) { return ed.id == id; }

void text_field_begin(u32 id, const char *s)
{
    ed.id = id;
    str_copy(ed.s, sizeof ed.s, s);
    ed.mark = 0;
    ed.at = (int)strlen(ed.s);
    ed.shift = 0;
    ed.drag = false;
    ui_set_focus(id);
}

bool text_field(u32 id, Rect r, char *buf, size_t cap, Align align)
{
    Act a = ui_act(id, r);
    bool mine = ed.id == id, done = false;
    if (a.hot) ui_set_cursor(CURSOR_TEXT);
    if (a.pressed && !mine) {
        text_field_begin(id, buf);
        mine = true;
    } else if (a.pressed) ed.drag = true;

    if (mine && ui_focus() == id) {
        keys();
        if (ui_key_hit(VK_ESCAPE)) { ed.id = 0; ui_set_focus(0); mine = false; }
        else if (ui_key_hit(VK_RETURN) || ui_key_hit(VK_TAB)) done = true;
    } else if (mine) done = true;       /* the keyboard went elsewhere */
    if (done) {
        str_copy(buf, cap, ed.s);
        ed.id = 0;
        if (ui_focus() == id) ui_set_focus(0);
        ui_dirty_all();
        mine = false;
    }

    draw_rect(r, dp(3), mine ? theme.press : a.hot ? theme.hover : theme.raised);
    Rect t = r;
    t.x0 += dp(7);
    t.x1 -= dp(7);
    if (!mine) {
        draw_text(t, align, FONT_REGULAR, TEXT_BODY, theme.text, buf);
        return done;
    }
    float px = TEXT_BODY * ui_scale(), cx = text_width_n(FONT_REGULAR, px, ed.s, (size_t)ed.at);
    ed.shift = fclamp(ed.shift, cx - rect_w(t) + 2, cx);
    if (a.held && ed.drag) {
        int i = 0;
        while (ed.s[i] && t.x0 - ed.shift + text_width_n(FONT_REGULAR, px, ed.s, (size_t)ahead(i)) - px * .25f < in.x) i = ahead(i);
        ed.at = i;
        if (a.pressed && !in.shift) ed.mark = i;
    }
    clip_push(t);
    float x = t.x0 - ed.shift, mx = text_width_n(FONT_REGULAR, px, ed.s, (size_t)ed.mark);
    if (ed.at != ed.mark)
        draw_rect((Rect){ x + fmin2(cx, mx), r.y0 + dp(4), x + fmax2(cx, mx), r.y1 - dp(4) }, dp(2), color_alpha(theme.accent, .35f));
    draw_text((Rect){ x, t.y0, x + 1e5f, t.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, ed.s);
    clip_pop();
    draw_rect(rect(floorf(x + cx), r.y0 + dp(5), fmax2(1, dp(1.5f)), rect_h(r) - dp(10)), 0, theme.accent);
    return false;
}

bool search_field(u32 id, Rect r, char *buf, size_t cap, const char *hint)
{
    Rect all = r, x = cut_right(&r, dp(22));
    char was[520];
    str_copy(was, sizeof was, buf);
    if (!buf[0]) r = all;
    if (text_field_open(id) && ui_focus() == id && ui_key_hit(VK_ESCAPE)) { ed.s[0] = 0; ed.at = ed.mark = 0; ed.id = 0; ui_set_focus(0); buf[0] = 0; }
    draw_rect(all, dp(3), theme.raised);
    text_field(id, r, buf, cap, ALIGN_LEFT);
    if (text_field_open(id)) str_copy(buf, cap, ed.s);
    if (was[0] && small_button(id ^ 0x5EA7, x, "close", hint, true)) { buf[0] = 0; ed.id = 0; ui_set_focus(0); }
    if (!buf[0] && !text_field_open(id)) {
        Rect t = all;
        draw_icon(cut_left(&t, dp(24)), "zoom", 12, theme.muted);
        draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.muted, hint);
    }
    if (!strcmp(was, buf)) return false;
    ui_dirty_all();
    return true;
}
