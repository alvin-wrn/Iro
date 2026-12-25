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

static int places(bool whole, double v) { return !whole ? 2 : v == floor(v) ? 0 : 1; }

bool slider(u32 id, Rect r, const char *label, double *v, double lo, double hi, double curve, const char *unit)
{
    static double first;                /* what it was before the first click of two */
    static float from, last;            /* where the drag began, and where along the bar it goes */
    static bool on_number;
    double before = *v;
    u32 typing = id ^ 0x5F1Du;
    r.y1 = fmin2(r.y1, r.y0 + dp(ROW_H));
    bool whole = hi - lo > 20;
    char s[32];
    snprintf(s, sizeof s, "%.*f%s", places(whole, *v), *v, unit);
    if (!text_field_open(typing) && tab_turn(typing)) {
        Rect seen = rect_and(r, clip_now());
        char now[32];
        snprintf(now, sizeof now, "%.*f", places(whole, *v), *v);
        text_field_begin(typing, now);
        if (rect_h(seen) < rect_h(r)) tab_seen(r);
    }
    if (text_field_open(typing)) {
        if (typed_number(typing, r, s, sizeof s, ALIGN_RIGHT)) {
            for (char *p = s; *p; p++) if (*p == ',') *p = '.';
            char *end;
            double n = strtod(s, &end);
            if (end != s) *v = n < lo ? lo : n > hi ? hi : n;
        }
        if (*v == before) return false;
        ui_dirty_all();
        return true;
    }
    Act a = ui_act(id, r);
    bool pulled = false;
    if (a.hot && in.pressed[MOUSE_RIGHT] && !ui_active()) {
        ui_grab(id);
        from = in.x;
        last = (float)pow((*v - lo) / (hi - lo), 1 / curve);
    }
    if (ui_active() == id && in.down[MOUSE_RIGHT] && !in.down[MOUSE_LEFT]) {
        pulled = true;
        if (in.x != from) {
            last = fclamp(last + (in.x - from) / fmax2(1, rect_w(r)) * (in.shift ? .1f : 1), 0, 1);
            from = in.x;
            *v = lo + (hi - lo) * pow(last, curve);
            if (whole) *v = fmax(lo, floor(*v + .5));
            snprintf(s, sizeof s, "%.*f%s", places(whole, *v), *v, unit);
        }
    }
    float number = r.x1 - text_dp(FONT_REGULAR, TEXT_SMALL, s) - dp(12);
    if (a.pressed) { on_number = in.x >= number; from = in.x; }
    if (on_number && a.held && fabsf(in.x - from) > dp(3)) on_number = false;
    if (a.hot && in.x >= number && !ui_active()) ui_set_cursor(CURSOR_TEXT);
    if (a.pressed && !a.twice) first = *v;
    if ((a.pressed && a.twice) || (a.clicked && on_number)) {
        if (a.twice) *v = first;
        snprintf(s, sizeof s, "%.*f", places(whole, *v), *v);
        ui_release();
        text_field_begin(typing, s);
    } else if (a.held && !on_number) {
        double t = fclamp((in.x - r.x0) / fmax2(1, rect_w(r) - 1), 0, 1);
        *v = lo + (hi - lo) * pow(t, curve);
        if (whole) *v = fmax(lo, floor(*v + .5));
        snprintf(s, sizeof s, "%.*f%s", places(whole, *v), *v, unit);
    }
    if (a.hot && in.wheel != 0 && in.ctrl) {
        double step = whole ? 1 : (hi - lo) / 100, n = *v + in.wheel * step * (in.shift ? 10 : 1);
        *v = n < lo ? lo : n > hi ? hi : n;
        in.wheel = 0;
    }
    float t = (float)pow(fmax(0, (*v - lo) / (hi - lo)), 1 / curve), x = floorf(r.x0 + rect_w(r) * fclamp(t, 0, 1) + .5f);
    bool lit = a.hot || a.held || pulled;
    draw_rect(r, ROUND, lit ? theme.hover : theme.raised);
    if (x > r.x0) {
        clip_push((Rect){ r.x0, r.y0, x, r.y1 });
        draw_rect(r, ROUND, color_mix(theme.raised, theme.accent, lit ? .3f : .2f));
        draw_rect((Rect){ x - dp(2), r.y1 - dp(5), x, r.y1 }, 0, theme.accent);      /* low: the text goes over it */
        clip_pop();
    }
    float w = text_dp(FONT_REGULAR, TEXT_SMALL, s);
    Rect in_ = { r.x0 + dp(7), r.y0, r.x1 - dp(7), r.y1 };
    draw_text(in_, ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, theme.text, s);
    in_.x1 -= w + dp(6);
    draw_text(in_, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, lit ? theme.text : color_mix(theme.muted, theme.text, .45f), label);
    if (*v == before) return false;
    ui_dirty_all();
    return true;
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

bool field_drag(u32 id, Rect r, double *v, double lo, double hi, double step)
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
        dragged.from = *v;
        dragged.sum = 0;
        dragged.x = in.x;
        return false;
    }
    if (!mine) return false;
    double by = (in.x - dragged.x) / dp(1) * step * (in.shift ? 10 : in.alt ? .1 : 1), before = *v;
    if (!in.down[MOUSE_LEFT]) dragged.id = 0;
    if (!by) return false;
    dragged.x = in.x;
    dragged.sum = dragged.sum + by;
    double n = dragged.from + dragged.sum, fine = step * .1;
    n = floor(n / fine + .5) * fine;
    *v = n < lo ? lo : n > hi ? hi : n;
    ui_dirty_all();
    return *v != before;
}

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
