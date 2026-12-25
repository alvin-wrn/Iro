#include "ui/widgets.h"
#include "core/str.h"
#include "ui/menu.h"
#include "ui/taborder.h"

#define ROUND dp(3)

float button_width(const char *label) { return text_dp(FONT_STRONG, TEXT_BODY, label) + dp(24); }

bool button(u32 id, Rect r, const char *label, ButtonKind kind, bool enabled)
{
    Act a = enabled ? ui_act(id, r) : (Act){ 0 };
    u32 bg = kind == BUTTON_PRIMARY ? theme.accent : kind == BUTTON_PLAIN ? theme.raised : 0;
    u32 fg = kind == BUTTON_PRIMARY ? theme.on_accent : theme.text;
    if (kind == BUTTON_PRIMARY) {
        if (a.held) bg = color_mix(bg, theme.window, .25f);
        else if (a.hot) bg = color_mix(bg, 0xFFFFFFFF, .25f);
    } else if (a.hot) bg = a.held ? theme.press : theme.hover;
    if (!enabled) { bg = color_alpha(bg, .45f); fg = color_alpha(fg, .45f); }
    draw_rect(r, ROUND, bg);
    draw_text(rect_inset(r, dp(4)), ALIGN_CENTER, FONT_STRONG, TEXT_BODY, fg, label);
    if (a.clicked) ui_dirty_all();
    return a.clicked;
}

bool icon_button(u32 id, Rect r, const char *icon, const char *tip, bool on)
{
    Act a = ui_act(id, r);
    if (on) draw_rect(r, ROUND, theme.press);
    else if (a.hot) draw_rect(r, ROUND, a.held ? theme.press : theme.hover);
    draw_icon(r, icon, 16, on ? theme.accent : a.hot ? theme.text : theme.muted);
    if (a.hot && tip) ui_tip(id, r, tip);
    if (a.clicked) ui_dirty_all();
    return a.clicked;
}

bool small_button(u32 id, Rect r, const char *icon, const char *tip, bool enabled)
{
    Act a = ui_act(id, r);
    if (a.hot && enabled) draw_rect(r, ROUND, a.held ? theme.press : theme.hover);
    draw_icon(r, icon, 14, !enabled ? color_alpha(theme.muted, .4f) : a.hot ? theme.text : theme.muted);
    if (a.hot && tip) ui_tip(id, r, tip);
    if (a.clicked && enabled) ui_dirty_all();
    return a.clicked && enabled;
}

bool toggle(u32 id, Rect r, const char *label, bool *v)
{
    Act a = ui_act(id, r);
    Rect sw = rect(r.x1 - dp(26), floorf((r.y0 + r.y1) / 2 - dp(7)), dp(26), dp(14));
    if (a.clicked) { *v = !*v; ui_dirty_all(); }
    draw_text((Rect){ r.x0, r.y0, sw.x0 - dp(6), r.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, a.hot ? theme.text : theme.muted, label);
    draw_rect(sw, dp(7), *v ? theme.accent : a.hot ? theme.press : theme.hover);
    float x = *v ? sw.x1 - dp(12) : sw.x0 + dp(2);
    draw_rect(rect(x, sw.y0 + dp(2), dp(10), dp(10)), dp(5), *v ? theme.on_accent : theme.muted);
    return a.clicked;
}

bool segments(u32 id, Rect r, const char *const *labels, int n, int *v, u32 off)
{
    bool hit = false;
    float w = rect_w(r) / (float)n;
    draw_rect(r, ROUND, theme.raised);
    for (int i = 0; i < n; i++) {
        Rect s = rect_round((Rect){ r.x0 + w * (float)i, r.y0, r.x0 + w * (float)(i + 1), r.y1 });
        bool dead = off >> i & 1;
        Act a = dead ? (Act){ 0 } : ui_act(id + (u32)i * 7919u, s);
        if (a.clicked && *v != i) { *v = i; hit = true; ui_dirty_all(); }
        bool on = *v == i;
        if (on || a.hot) draw_rect(rect_inset(s, dp(1)), dp(2), on ? theme.press : theme.hover);
        draw_text(rect_inset(s, dp(3)), ALIGN_CENTER, on ? FONT_STRONG : FONT_REGULAR, TEXT_SMALL,
                  on ? theme.accent : dead ? color_alpha(theme.muted, .45f) : theme.text, labels[i]);
    }
    return hit;
}

bool choice_row(u32 id, Rect r, const char *label, const char *detail, bool on)
{
    Act a = ui_act(id, r);
    float cy = floorf((r.y0 + r.y1) / 2);
    draw_rect(r, ROUND, a.hot ? theme.hover : theme.raised);
    draw_arc(r.x0 + dp(15), cy, dp(6), on ? dp(4) : dp(1.5f), 0, 7, on ? theme.accent : theme.muted);
    Rect t = { r.x0 + dp(29), r.y0, r.x1 - dp(8), r.y1 };
    if (detail && *detail) {
        draw_text((Rect){ t.x0, cy - dp(16), t.x1, cy }, ALIGN_LEFT, FONT_STRONG, TEXT_BODY, theme.text, label);
        draw_text((Rect){ t.x0, cy - dp(1), t.x1, cy + dp(15) }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, detail);
    } else draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, label);
    if (a.clicked) ui_dirty_all();
    return a.clicked;
}

Rect labelled(Rect *c, const char *label, float width)
{
    Rect r = cut_top(c, dp(ROW_H));
    cut_top(c, dp(ROW_GAP));
    field_name(cut_left(&r, dp(width)), label);
    return r;
}

static struct { Rect r; char s[64]; } named;            /* the last name, until a field takes it */
static struct { u32 id, gesture; double from, sum; float x; } dragged;

void field_name(Rect r, const char *label)
{
    draw_text(r, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, label);
    named.r = r;
    str_copy(named.s, sizeof named.s, label);
}

double field_step(int decimals) { return decimals > 2 ? .01 : decimals == 2 ? .1 : 1; }
u32 field_gesture(void) { return dragged.id && in.down[MOUSE_LEFT] ? dragged.gesture : 0; }

/* Where a value is along the way that the mouse goes: by steps, and what grows, once it is over a
   hundred of them, by hundredths of itself. */
static double along(double v, double step, bool grows) { return grows && v > 100 * step ? 100 + 100 * log(v / (100 * step)) : v / step; }
static double value_at(double p, double step, bool grows) { return grows && p > 100 ? 100 * step * exp((p - 100) / 100) : p * step; }

bool field_pull(u32 id, Rect r, double *v, double lo, double hi, double step, double fine, bool grows)
{
    Rect l = named.r;
    named.r = (Rect){ 0 };
    if (rect_empty(l) || l.y0 >= r.y1 || l.y1 <= r.y0 || l.x1 > r.x0 + 1) return false;
    id ^= 0x5C7B1Du;
    Act a = ui_act(id, l);
    bool mine = dragged.id == id;
    if (a.hot || mine) { ui_set_cursor(CURSOR_WE); draw_text(l, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, named.s); }
    if (a.pressed) {
        dragged.id = id;
        dragged.gesture = ui_gesture();
        dragged.from = along(*v, step, grows);
        dragged.sum = 0;
        dragged.x = in.x;
        return false;
    }
    if (!mine) return false;
    double by = (in.x - dragged.x) / dp(1) * (in.shift ? 10 : in.alt ? .1 : 1), before = *v;
    if (!in.down[MOUSE_LEFT]) dragged.id = 0;
    if (!by) return false;
    dragged.x = in.x;
    dragged.sum += by;
    double n = value_at(dragged.from + dragged.sum, step, grows);
    n = floor(n / fine + .5) * fine;
    if (n < lo || n > hi) {             /* and back at once, not after undoing what was left over */
        n = n < lo ? lo : hi;
        dragged.sum = along(n, step, grows) - dragged.from;
    }
    *v = n;
    ui_dirty_all();
    return *v != before;
}

bool field_drag(u32 id, Rect r, double *v, double lo, double hi, double step) { return field_pull(id, r, v, lo, hi, step, step * .1, false); }
static struct { u32 id; int value; bool ready; } picked;
static u32 open_list;
static void pick(void *n) { picked.id = open_list; picked.value = (int)(intptr_t)n; picked.ready = true; }

bool dropdown(u32 id, Rect r, const char *const *names, int n, const u8 *groups, int *v)
{
    Act a = ui_act(id, r);
    bool mine = open_list == id && menu_is_open();
    draw_rect(r, ROUND, a.held || mine ? theme.press : a.hot ? theme.hover : theme.raised);
    Rect t = r;
    draw_icon(cut_right(&t, dp(20)), "chevron", 12, theme.muted);
    t.x0 += dp(7);
    draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, *v >= 0 && *v < n ? names[*v] : "");
    if (a.pressed) {                    /* with the press, not the release: it is seen sooner */
        MenuItem *m = mem_alloc((size_t)n * sizeof *m);
        for (int i = 0; i < n; i++) {
            str_copy(m[i].label, sizeof m[i].label, names[i]);
            m[i].checked = i == *v;
            m[i].group = groups ? groups[i] : 0;
            m[i].run = pick;
            m[i].user = (void *)(intptr_t)i;
        }
        open_list = id;
        menu_open(m, n, r);
        mem_free(m);
    }
    if (!picked.ready || picked.id != id) return false;
    picked.ready = false;
    if (picked.value == *v || picked.value >= n) return false;
    *v = picked.value;
    ui_dirty_all();
    return true;
}

bool number_field(u32 id, Rect r, double *v, double lo, double hi, int decimals, const char *unit)
{
    char s[48];
    snprintf(s, sizeof s, "%.*f", decimals, *v);
    if (decimals) {                     /* 12.50 is 12.5 */
        char *e = s + strlen(s) - 1;
        while (*e == '0') *e-- = 0;
        if (*e == '.') *e = 0;
    }
    if (*unit) { size_t n = strlen(s); snprintf(s + n, sizeof s - n, " %s", unit); }
    double before = *v;
    field_drag(id, r, v, lo, hi, strcmp(unit, "\xC2\xB0") ? field_step(decimals) : 1);
    if (ui_over(r) && in.wheel != 0 && in.ctrl && ui_focus() != id) {      /* without Ctrl it goes on scrolling the panel */
        double n = *v + in.wheel * (in.shift ? 10 : 1);
        *v = n < lo ? lo : n > hi ? hi : n;
        in.wheel = 0;
    }
    if (typed_number(id, r, s, sizeof s, ALIGN_LEFT)) {
        for (char *p = s; *p; p++) if (*p == ',') *p = '.';
        char *end;
        double n = strtod(s, &end);
        if (end != s) *v = n < lo ? lo : n > hi ? hi : n;
    }
    if (*v == before) return false;
    ui_dirty_all();
    return true;
}
Rect scroll_begin(u32 id, Rect r, Scroll *s)
{
    float room = rect_h(r), most = fmax2(0, s->height - room);
    (void)id;
    if (ui_over(r) && in.wheel != 0 && !in.ctrl) s->y -= in.wheel * dp(44);
    s->y = floorf(fclamp(s->y, 0, most));
    clip_push(r);
    Rect c = r;
    c.y0 -= s->y;
    c.y1 = c.y0 + 1e6f;
    if (most > 0) c.x1 -= dp(7);
    return c;
}

void scroll_end(u32 id, Rect r, Scroll *s, float height)
{
    float room = rect_h(r), most = fmax2(0, height - room);
    Rect goal;
    if (tab_wanted(&goal)) {                  /* the field that Tab came to */
        float y = s->y;
        if (goal.y0 < r.y0) y -= r.y0 - goal.y0 + dp(ROW_GAP);
        else if (goal.y1 > r.y1) y += goal.y1 - r.y1 + dp(ROW_GAP);
        s->y = floorf(fclamp(y, 0, most));
        ui_dirty_all();
    }
    if (s->height != height) {              /* known only now: lay it out again with it */
        s->height = height;
        ui_dirty_all();
    }
    if (most > 0) {
        float h = fmax2(dp(24), room * room / height), y = r.y0 + (room - h) * fclamp(s->y / most, 0, 1);
        Rect bar = { r.x1 - dp(8), r.y0, r.x1 + dp(4), r.y1 };
        static float grab;
        Act a = ui_act(id, bar);
        if (a.pressed) grab = in.y >= y && in.y < y + h ? in.y - y : h / 2;
        if (a.held) {
            float to = floorf(fclamp((in.y - grab - r.y0) / fmax2(1, room - h), 0, 1) * most);
            if (to != s->y) { s->y = to; ui_dirty_all(); }
        }
        draw_rect(rect(r.x1 - dp(4), y, dp(4), h), dp(2), a.hot || a.held ? theme.muted : theme.press);
    }
    clip_pop();
}
