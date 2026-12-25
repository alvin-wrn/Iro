#include "tools/sway_editor.h"
#include "i18n/lang.h"
#include "ui/values.h"

#define HIGH 112.f

static int which[2], point[2];          /* the curve that is seen, and the point last taken of it */
static float dx, dy;
static bool held;

typedef struct { Rect b; float range; } Plot;

static float px(const Plot *p, float x) { return p->b.x0 + x * rect_w(p->b); }
static float py(const Plot *p, float y) { return (p->b.y0 + p->b.y1) / 2 - fclamp(y / p->range, -1, 1) * rect_h(p->b) / 2; }
static float back_y(const Plot *p, float y) { return ((p->b.y0 + p->b.y1) / 2 - y) / (rect_h(p->b) / 2) * p->range; }

static int under(const Plot *p, const Sway *s)
{
    float best = dp(10);
    int hit = -1;
    for (int i = 0; i < s->n; i++) {
        float d = hypotf(px(p, s->at[i][0]) - in.x, py(p, s->at[i][1]) - in.y);
        if (d < best) { best = d; hit = i; }
    }
    return hit;
}

static void short_number(char *out, size_t cap, double v, const char *unit) { snprintf(out, cap, "%.4g%s", v + 0., unit); }

static void graph(Rect r, u32 me, int id, Sway *s, const char *unit)
{
    Plot p = { rect_inset(r, dp(10)), s->range };
    Act a = ui_act(me, r);
    if (a.pressed) {
        int hit = under(&p, s);
        if (hit < 0) hit = sway_add(s, (in.x - p.b.x0) / rect_w(p.b), fclamp(back_y(&p, in.y), -s->range, s->range));
        held = hit >= 0;
        if (held) { point[id] = hit; dx = px(&p, s->at[hit][0]) - in.x; dy = py(&p, s->at[hit][1]) - in.y; }
        ui_dirty_all();
    }
    if (a.held && held && point[id] < s->n) {
        float y = fclamp(back_y(&p, in.y + dy), -s->range, s->range), step = s->range / 90;
        if (!in.alt) y = floorf(y / step + .5f) * step;             /* whole ones, and 0 is easy to find */
        if (fabsf(y) < step / 2) y = 0;
        sway_move(s, point[id], (in.x + dx - p.b.x0) / rect_w(p.b), y);
    }
    if (a.menu) { sway_remove(s, under(&p, s)); point[id] = 0; ui_dirty_all(); }
    draw_rect(r, dp(3), theme.raised);
    float zero = floorf(py(&p, 0));
    draw_rect((Rect){ p.b.x0, zero, p.b.x1, zero + 1 }, 0, theme.press);
    char t[32];
    Rect in_ = { r.x0 + dp(5), r.y0 + dp(2), r.x1 - dp(5), r.y1 - dp(2) }, top = cut_top(&in_, dp(13)), low = cut_bottom(&in_, dp(13));
    u32 faint = color_alpha(theme.muted, .8f);
    short_number(t, sizeof t, s->range, unit);
    draw_text(top, ALIGN_LEFT, FONT_REGULAR, 9.5f, faint, t);
    short_number(t, sizeof t, -s->range, unit);
    draw_text(low, ALIGN_LEFT, FONT_REGULAR, 9.5f, faint, t);
    short_number(t, sizeof t, s->cycle, " px");
    draw_text(low, ALIGN_RIGHT, FONT_REGULAR, 9.5f, faint, t);
    float step = fmax2(2, dp(2)), lx = p.b.x0, ly = py(&p, s->at[0][1]);
    for (float x = lx; x < p.b.x1;) {
        x = fmin2(x + step, p.b.x1);
        float at = (x - p.b.x0) / rect_w(p.b), y = py(&p, at >= 1 ? s->at[s->n - 1][1] : sway_at(s, at * s->cycle));
        draw_line(lx, ly, x, y, dp(1.5f), theme.accent);
        lx = x;
        ly = y;
    }
    int hot = a.held && held ? point[id] : a.hot ? under(&p, s) : -1;
    for (int i = 0; i < s->n; i++) {
        float x = px(&p, s->at[i][0]), y = py(&p, s->at[i][1]), k = dp(i == hot ? 5 : 4);
        draw_rect((Rect){ x - k, y - k, x + k, y + k }, k, i == hot ? theme.text : theme.accent);
        if (i == point[id]) continue;
        k -= dp(1.5f);
        draw_rect((Rect){ x - k, y - k, x + k, y + k }, k, theme.raised);
    }
    if (a.hot && !a.held) { ui_set_cursor(hot >= 0 ? CURSOR_HAND : CURSOR_CROSS); if (hot < 0) ui_tip(me, r, tr("sway.hint")); }
}

void sway_editor(Rect *r, int id, Sway *all)
{
    char names[SWAYS][64], key[24];
    const char *list[SWAYS];
    for (int i = 0; i < SWAYS; i++) {
        snprintf(key, sizeof key, "sway.%s", sway_ids[i]);
        snprintf(names[i], sizeof names[i], "%s%s", tr(key), sway_idle(&all[i]) ? "" : " \xE2\x80\xA2");       /* those that do something */
        list[i] = names[i];
    }
    Rect row = cut_top(r, dp(ROW_H));
    cut_top(r, dp(ROW_GAP));
    Sway *s = &all[which[id]];
    if (small_button(ui_id("sway usual", id), cut_right(&row, dp(ROW_H)), "clear", tr("sway.none"), !sway_idle(s) || s->n > 2)) { *s = sway_usual(which[id]); point[id] = 0; }
    cut_right(&row, dp(2));
    if (dropdown(ui_id("sway kind", id), row, list, SWAYS, NULL, &which[id])) point[id] = 0;
    s = &all[which[id]];
    const char *unit = sway_units[which[id]];
    graph(cut_top(r, dp(HIGH)), ui_id("sway", id), id, s, unit);
    cut_top(r, dp(ROW_GAP));

    /* the same with numbers: the point taken, and what the graph covers */
    int k = point[id] = imin(point[id], s->n - 1);
    double x = s->at[k][0] * s->cycle, y = s->at[k][1], cycle = s->cycle, range = s->range;
    row = labelled(r, tr("sway.point"), 76);
    Rect left = cut_left(&row, floorf((rect_w(row) - dp(ROW_GAP)) / 2));
    cut_left(&row, dp(ROW_GAP));
    bool hit = number_field(ui_id("sway x", id), left, &x, 0, cycle, 2, "px");
    hit |= number_field(ui_id("sway y", id), row, &y, -1e4, 1e4, 2, unit);
    if (hit) { sway_move(s, k, (float)(x / cycle), (float)y); s->range = fmax2(s->range, fabsf((float)y)); }
    row = labelled(r, tr("sway.cycle"), 76);
    left = cut_left(&row, floorf((rect_w(row) - dp(ROW_GAP)) / 2));
    cut_left(&row, dp(ROW_GAP));
    if (number_field(ui_id("sway cycle", id), left, &cycle, .5, 1e5, 2, "px")) s->cycle = (float)cycle;
    if (ui_over(left)) ui_tip(ui_id("sway cycle", id), left, tr("sway.cycle.hint"));
    if (number_field(ui_id("sway range", id), row, &range, 1, 1e4, 1, unit)) {
        float most = 0;
        for (int i = 0; i < s->n; i++) most = fmax2(most, fabsf(s->at[i][1]));
        s->range = fmax2((float)range, most);           /* no point is left out of sight */
    }
    if (ui_over(row)) ui_tip(ui_id("sway range", id), row, tr("sway.range.hint"));
}
