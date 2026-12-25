/* A text field of one line. Only one can have the keyboard, so there is one state. */
#include "core/str.h"
#include "platform/win.h"
#include "ui/taborder.h"
#include "ui/typing.h"
#include "ui/widgets.h"

static struct { u32 id; Editing e; float shift, from; bool drag, first; } ed;
/* What was in the one that was open when another was pressed: it takes it when it is drawn. */
static struct { u32 id, gesture; char *s; } left;

bool text_field_open(u32 id) { return ed.id == id; }

void text_field_begin(u32 id, const char *s)
{
    if (ed.id && ed.id != id) {
        mem_free(left.s);
        left.id = ed.id;
        left.gesture = ui_gesture();
        left.s = mem_strdup(ed.e.s);
    }
    ed.id = id;
    editing_begin(&ed.e, s);
    editing_put(&ed.e, ed.e.n, 0);
    ed.shift = 0;
    ed.drag = false;
    ui_set_focus(id);
}

static void leave(u32 id)
{
    ed.id = 0;
    if (ui_focus() == id) ui_set_focus(0);
    ui_dirty_all();
}

static void edge(int to)
{
    for (int i = 0; i < ed.e.c.n; i++) { ed.e.c.v[i].at = to; if (!in.shift) ed.e.c.v[i].mark = to; }
    editing_tidy(&ed.e);
}

/* The number it begins with, one more or one less; ten with Shift. What follows stays. */
static bool step(int by)
{
    char *s = mem_strdup(ed.e.s), *end, out[600];
    for (char *p = s; *p; p++) if (*p == ',') *p = '.';
    double v = strtod(s, &end) + by * (in.shift ? 10 : 1);
    bool any = end != s;
    if (any) {
        const char *dot = memchr(s, '.', (size_t)(end - s));
        snprintf(out, sizeof out, "%.*f%s", dot ? imin(6, (int)(end - dot) - 1) : 0, v, ed.e.s + (end - s));
        editing_put(&ed.e, ed.e.n, 0);
        editing_insert(&ed.e, out);
        editing_put(&ed.e, ed.e.n, 0);
    }
    mem_free(s);
    return any;
}

static float wide(int n) { return text_width_n(FONT_REGULAR, TEXT_BODY * ui_scale(), ed.e.s, (size_t)n); }

static int at_x(float x)
{
    int i = 0;
    while (i < ed.e.n) {
        int k = editing_ahead(&ed.e, i, false);
        if ((wide(i) + wide(k)) / 2 > x) break;
        i = k;
    }
    return i;
}

static void mouse(Act a, Rect t)
{
    int at = at_x(in.x - t.x0 + ed.shift);
    if (a.pressed) { ed.drag = !ed.first || in.clicks > 1; ed.from = in.x; if (ed.drag) typing_press(&ed.e, at, in.clicks); return; }
    if (!ed.drag && ed.first && fabsf(in.x - ed.from) > dp(3)) {    /* the press that opened it chose all, but it was to choose a part */
        typing_press(&ed.e, at_x(ed.from - t.x0 + ed.shift), 1);
        ed.drag = true;
    }
    if (ed.drag) typing_reach(&ed.e, at);
}

static bool field(u32 id, Rect r, char *buf, size_t cap, Align align, bool number)
{
    Act a = ui_act(id, r);
    bool mine = ed.id == id, done = false, stepped = false;
    if (a.hot) ui_set_cursor(CURSOR_TEXT);
    if (tab_turn(id) && !mine) {
        Rect seen = rect_and(r, clip_now());
        text_field_begin(id, buf);
        if (rect_h(seen) < rect_h(r)) tab_seen(r);
        mine = true;
    } else if (a.pressed) {
        ed.first = !mine;
        if (!mine) text_field_begin(id, buf);
        mine = true;
    }
    if (!mine && left.s && left.id == id) {
        bool now = left.gesture == ui_gesture() && strcmp(left.s, buf);
        if (now) str_copy(buf, cap, left.s);
        mem_free(left.s);
        left.s = NULL;
        done = now;
        if (now) ui_dirty_all();
    }

    if (mine && ui_focus() == id) {
        typing_sides(&ed.e);
        if (ui_key_hit(VK_HOME)) edge(0);
        if (ui_key_hit(VK_END)) edge(ed.e.n);
        for (int up = 0; up < 2; up++)
            while (ui_key_hit(up ? VK_UP : VK_DOWN)) { if (number) stepped |= step(up ? 1 : -1); else edge(up ? 0 : ed.e.n); }
        typing_edit(&ed.e, false);
        if (ui_key_hit(VK_ESCAPE)) {
            if (ed.e.c.n > 1) editing_alone(&ed.e);
            else { leave(id); mine = false; }
        }
        else if (ui_key_hit(VK_RETURN)) done = true;
        else if (ui_key_hit(VK_TAB)) { done = true; tab_from(id, in.shift); }
    } else if (mine) done = true;       /* the keyboard went elsewhere */
    if (mine && (done || stepped)) str_copy(buf, cap, ed.e.s);
    if (mine && done) { leave(id); mine = false; }

    draw_rect(r, dp(3), mine ? theme.press : a.hot ? theme.hover : theme.raised);
    Rect t = r;
    t.x0 += dp(7);
    t.x1 -= dp(7);
    if (!mine) {
        draw_text(t, align, FONT_REGULAR, TEXT_BODY, theme.text, buf);
        return done;
    }
    if (a.held) mouse(a, t);
    float cx = wide(editing_main(&ed.e)->at);
    ed.shift = fmax2(0, fclamp(ed.shift, cx - rect_w(t) + 2, cx));
    clip_push(t);
    float x = t.x0 - ed.shift;
    for (int i = 0; i < ed.e.c.n; i++) {
        Caret c = ed.e.c.v[i];
        if (c.at != c.mark) draw_rect((Rect){ x + wide(caret_from(c)), r.y0 + dp(4), x + wide(caret_to(c)), r.y1 - dp(4) }, dp(2), color_alpha(theme.accent, .35f));
    }
    draw_text((Rect){ x, t.y0, x + 1e5f, t.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, ed.e.s);
    clip_pop();
    for (int i = 0; i < ed.e.c.n; i++) {
        float at = floorf(x + wide(ed.e.c.v[i].at));
        if (at >= t.x0 - 1 && at <= t.x1 + 1) draw_rect(rect(at, r.y0 + dp(5), fmax2(1, dp(1.5f)), rect_h(r) - dp(10)), 0, theme.accent);
    }
    if (stepped) ui_dirty_all();
    return stepped;
}

bool text_field(u32 id, Rect r, char *buf, size_t cap, Align align) { return field(id, r, buf, cap, align, false); }
bool typed_number(u32 id, Rect r, char *buf, size_t cap, Align align) { return field(id, r, buf, cap, align, true); }

bool search_field(u32 id, Rect r, char *buf, size_t cap, const char *hint)
{
    Rect all = r, x = cut_right(&r, dp(22));
    char was[520];
    str_copy(was, sizeof was, buf);
    if (!buf[0]) r = all;
    if (text_field_open(id) && ui_focus() == id && ui_key_hit(VK_ESCAPE)) { leave(id); buf[0] = 0; }
    draw_rect(all, dp(3), theme.raised);
    text_field(id, r, buf, cap, ALIGN_LEFT);
    if (text_field_open(id)) str_copy(buf, cap, ed.e.s);
    if (was[0] && small_button(id ^ 0x5EA7, x, "close", hint, true)) { buf[0] = 0; leave(id); }
    if (!buf[0] && !text_field_open(id)) {
        Rect t = all;
        draw_icon(cut_left(&t, dp(24)), "zoom", 12, theme.muted);
        draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.muted, hint);
    }
    if (!strcmp(was, buf)) return false;
    ui_dirty_all();
    return true;
}
