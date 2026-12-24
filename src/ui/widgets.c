#include "ui/widgets.h"
#include "core/str.h"

float button_width(const char *label) { return text_dp(FONT_STRONG, TEXT_BODY, label) + dp(28); }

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
    draw_rect(r, dp(7), bg);
    draw_text(rect_inset(r, dp(6)), ALIGN_CENTER, FONT_STRONG, TEXT_BODY, fg, label);
    if (a.clicked) ui_dirty_all();
    return a.clicked;
}

bool icon_button(u32 id, Rect r, const char *icon, const char *tip, bool on)
{
    Act a = ui_act(id, r);
    if (on) draw_rect(r, dp(7), theme.accent);
    else if (a.hot) draw_rect(r, dp(7), a.held ? theme.press : theme.hover);
    draw_icon(r, icon, 18, on ? theme.on_accent : a.hot ? theme.text : theme.muted);
    if (a.hot && tip) ui_tip(id, r, tip);
    if (a.clicked) ui_dirty_all();
    return a.clicked;
}

bool toggle(u32 id, Rect r, const char *label, bool *v)
{
    Act a = ui_act(id, r);
    Rect sw = rect(r.x1 - dp(34), floorf((r.y0 + r.y1) / 2 - dp(10)), dp(34), dp(20));
    if (a.clicked) { *v = !*v; ui_dirty_all(); }
    draw_text((Rect){ r.x0, r.y0, sw.x0 - dp(8), r.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, label);
    draw_rect(sw, dp(10), *v ? theme.accent : a.hot ? theme.press : theme.hover);
    float x = *v ? sw.x1 - dp(17) : sw.x0 + dp(3);
    draw_rect(rect(x, sw.y0 + dp(3), dp(14), dp(14)), dp(7), *v ? theme.on_accent : theme.muted);
    return a.clicked;
}

bool segments(u32 id, Rect r, const char *const *labels, int n, int *v, u32 off)
{
    bool hit = false;
    float w = rect_w(r) / (float)n;
    draw_rect(r, dp(8), theme.raised);
    for (int i = 0; i < n; i++) {
        Rect s = rect_round((Rect){ r.x0 + w * (float)i, r.y0, r.x0 + w * (float)(i + 1), r.y1 });
        bool dead = off >> i & 1;
        Act a = dead ? (Act){ 0 } : ui_act(id + (u32)i * 7919u, s);
        if (a.clicked && *v != i) { *v = i; hit = true; ui_dirty_all(); }
        bool on = *v == i;
        if (on || a.hot) draw_rect(rect_inset(s, dp(2)), dp(6), on ? theme.accent : theme.hover);
        draw_text(rect_inset(s, dp(5)), ALIGN_CENTER, on ? FONT_STRONG : FONT_REGULAR, TEXT_SMALL,
                  on ? theme.on_accent : dead ? color_alpha(theme.muted, .45f) : theme.text, labels[i]);
    }
    return hit;
}

bool choice_row(u32 id, Rect r, const char *label, const char *detail, bool on)
{
    Act a = ui_act(id, r);
    float cy = (r.y0 + r.y1) / 2;
    draw_rect(r, dp(8), a.hot ? theme.hover : theme.raised);
    draw_arc(r.x0 + dp(20), cy, dp(8), on ? dp(5) : dp(2), 0, 7, on ? theme.accent : theme.muted);
    Rect t = { r.x0 + dp(38), r.y0, r.x1 - dp(10), r.y1 };
    if (detail && *detail) {
        draw_text((Rect){ t.x0, cy - dp(19), t.x1, cy + dp(1) }, ALIGN_LEFT, FONT_STRONG, TEXT_BODY, theme.text, label);
        draw_text((Rect){ t.x0, cy, t.x1, cy + dp(18) }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, detail);
    } else draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, label);
    if (a.clicked) ui_dirty_all();
    return a.clicked;
}

bool slider(u32 id, Rect r, const char *label, double *v, double lo, double hi, double curve, const char *unit)
{
    double before = *v;
    Rect top = cut_top(&r, dp(21)), field = top;
    field.x0 = field.x1 - dp(62);
    draw_text((Rect){ top.x0, top.y0, field.x0 - dp(4), top.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, label);

    float half = dp(6), cy = floorf(r.y0 + dp(8)), x0 = r.x0 + half, x1 = r.x1 - half;
    Rect zone = { r.x0, r.y0, r.x1, r.y0 + dp(17) };
    Act a = ui_act(id, zone);
    if (a.pressed || a.held) {
        double t = fclamp((in.x - x0) / fmax2(1, x1 - x0), 0, 1);
        *v = lo + (hi - lo) * pow(t, curve);
        if (hi - lo > 20) *v = floor(*v + .5);
    }
    if (a.hot && in.wheel != 0 && in.ctrl) {
        double t = pow((*v - lo) / (hi - lo), 1 / curve) + in.wheel * .02;
        *v = lo + (hi - lo) * pow(t < 0 ? 0 : t > 1 ? 1 : t, curve);
    }

    char s[32];
    snprintf(s, sizeof s, hi - lo > 20 ? "%.0f%s" : "%.2f%s", *v, unit);
    if (text_field(id ^ 0x5F1Du, field, s, sizeof s, ALIGN_RIGHT)) {
        for (char *p = s; *p; p++) if (*p == ',') *p = '.';
        char *end;
        double n = strtod(s, &end);
        if (end != s) *v = n < lo ? lo : n > hi ? hi : n;
    }

    float t = (float)pow((*v - lo) / (hi - lo), 1 / curve), kx = x0 + (x1 - x0) * fclamp(t, 0, 1);
    draw_rect((Rect){ r.x0, cy - dp(2), r.x1, cy + dp(2) }, dp(2), theme.raised);
    draw_rect((Rect){ r.x0, cy - dp(2), kx, cy + dp(2) }, dp(2), theme.accent);
    float k = a.hot || a.held ? half + dp(1) : half;
    draw_rect((Rect){ kx - k, cy - k, kx + k, cy + k }, k, theme.accent);
    if (*v == before) return false;
    ui_dirty_all();
    return true;
}

Rect scroll_begin(u32 id, Rect r, Scroll *s)
{
    float room = rect_h(r), most = fmax2(0, s->height - room);
    (void)id;
    if (ui_over(r) && in.wheel != 0 && !in.ctrl) s->y -= in.wheel * dp(56);
    s->y = floorf(fclamp(s->y, 0, most));
    clip_push(r);
    Rect c = r;
    c.y0 -= s->y;
    c.y1 = c.y0 + 1e6f;
    if (most > 0) c.x1 -= dp(8);
    return c;
}

void scroll_end(u32 id, Rect r, Scroll *s, float height)
{
    float room = rect_h(r), most = fmax2(0, height - room);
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
