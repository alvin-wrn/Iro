/* What the composition measures, in figures and in words; the same goes over the canvas. */
#include "canvas/insight.h"
#include "core/str.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "panels/swatches.h"
#include "tools/color.h"
#include "ui/widgets.h"

static Scroll scroll;

static void say(Rect *c, u32 color, const char *s) { cut_top(c, draw_paragraph(*c, TEXT_BODY, color, s, true)); cut_top(c, dp(ROW_GAP)); }
static void note(Rect *c, const char *s) { cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.muted, s, true)); cut_top(c, dp(ROW_GAP)); }
static void head(Rect *c, const char *key) { cut_top(c, dp(6)); draw_text(cut_top(c, dp(ROW_H)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(key)); }
static int percent(double v) { return (int)floor(v * 100 + .5); }

/* A name in the middle of a sentence. */
static const char *low(const char *s, char out[48]) { str_copy(out, 48, s); if (*out >= 'A' && *out <= 'Z') *out = (char)(*out + 32); return out; }
static void part_text(char out[16], double v) { if (v > 0 && v < .01) str_copy(out, 16, "< 1 %"); else snprintf(out, 16, "%d %%", percent(v)); }

/* Two sides of one thing: the longest is the one that has more. */
static void balance(Rect *c, const char *a, const char *b, double part)
{
    char s[64];
    Rect names = cut_top(c, dp(ROW_H)), bar = cut_top(c, dp(8));
    snprintf(s, sizeof s, "%s  %d %%", a, percent(part));
    draw_text(names, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, s);
    snprintf(s, sizeof s, "%d %%  %s", 100 - percent(part), b);
    draw_text(names, ALIGN_RIGHT, FONT_REGULAR, TEXT_BODY, theme.text, s);
    float x = floorf(bar.x0 + rect_w(bar) * (float)part), mid = floorf((bar.x0 + bar.x1) / 2);
    draw_rect((Rect){ bar.x0, bar.y0, fmax2(bar.x0, x - 1), bar.y1 }, dp(2), part >= .5 ? theme.accent : theme.press);
    draw_rect((Rect){ fmin2(bar.x1, x + 1), bar.y0, bar.x1, bar.y1 }, dp(2), part < .5 ? theme.accent : theme.press);
    draw_rect((Rect){ mid, bar.y0 - dp(2), mid + 1, bar.y1 + dp(2) }, 0, theme.text);
    cut_top(c, dp(8));
}

static void meter(Rect *c, const char *name, double part, u32 color)
{
    char s[16];
    Rect row = cut_top(c, dp(ROW_H)), at = cut_left(&row, floorf(rect_w(row) * .4f));
    if (color) { Rect k = cut_left(&at, dp(14)); float y = floorf((k.y0 + k.y1) / 2); draw_rect((Rect){ k.x0, y - dp(4), k.x0 + dp(8), y + dp(4) }, dp(2), color); }
    draw_text(at, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, name);
    snprintf(s, sizeof s, "%d %%", percent(part));
    draw_text(cut_right(&row, dp(40)), ALIGN_RIGHT, FONT_REGULAR, TEXT_BODY, theme.text, s);
    float y = floorf((row.y0 + row.y1) / 2);
    Rect bar = { row.x0, y - dp(3), row.x1, y + dp(3) };
    draw_rect(bar, dp(2), theme.raised);
    bar.x1 = bar.x0 + floorf(rect_w(bar) * fclamp((float)part, 0, 1));
    if (bar.x1 > bar.x0) draw_rect(bar, dp(2), color ? color : theme.accent);
}

/* ---- the weight ---- */

static void weight(Rect *c, const Weight *w)
{
    char s[256], side_[48], up_[48];
    if (!w->any) { say(c, theme.text, tr("analysis.even")); return; }
    double x = fabs(w->lean_x), y = fabs(w->lean_y);
    const char *side = low(tr(w->lean_x < 0 ? "analysis.left" : "analysis.right"), side_), *up = low(tr(w->lean_y < 0 ? "analysis.top" : "analysis.bottom"), up_);
    if (fmax(x, y) < .05) say(c, theme.text, tr("analysis.centered"));
    else {
        const char *much = tr(fmax(x, y) < .15 ? "analysis.leans.little" : "analysis.leans.much");
        if (y < fmax(.05, x * .35)) snprintf(s, sizeof s, "%s: %s", much, side);
        else if (x < fmax(.05, y * .35)) snprintf(s, sizeof s, "%s: %s", much, up);
        else snprintf(s, sizeof s, "%s: %s, %s", much, up, side);
        say(c, theme.text, s);
    }
    balance(c, tr("analysis.left"), tr("analysis.right"), w->left);
    balance(c, tr("analysis.top"), tr("analysis.bottom"), w->top);
    meter(c, tr("analysis.spread"), w->spread, 0);
    cut_top(c, dp(8));
    note(c, tr("analysis.weight.hint"));
}

/* ---- the lines ---- */

static void rose(Rect r, const Lines *l)
{
    float x = floorf((r.x0 + r.x1) / 2), y = floorf((r.y0 + r.y1) / 2), k = fmin2(rect_w(r), rect_h(r)) / 2 - dp(2);
    draw_rect((Rect){ x - k, y - k, x + k, y + k }, k, theme.raised);
    for (int i = 0; i < ROSE; i++) {
        float a = ((float)i * 5 + 2.5f) * IRO_PI / 180, n = l->rose[i] * (k - dp(4)), d = (float)i * 5 + 2.5f;
        if (n < dp(1)) continue;
        u32 color = insight_way[d <= 15 || d >= 165 ? FLOW_CALM : d >= 75 && d <= 105 ? FLOW_FIRM : FLOW_DYNAMIC];
        draw_line(x - cosf(a) * n, y - sinf(a) * n, x + cosf(a) * n, y + sinf(a) * n, dp(3), color);
    }
}

static void lines(Rect *c, const Lines *l)
{
    static const char *const way[FLOWS] = { "analysis.calm", "analysis.firm", "analysis.dynamic" };
    char s[256];
    if (!l->v.n) { say(c, theme.text, tr("analysis.no.lines")); return; }
    int top = l->way[FLOW_CALM] >= l->way[FLOW_FIRM] ? FLOW_CALM : FLOW_FIRM;
    if (l->way[FLOW_DYNAMIC] > .5) top = FLOW_DYNAMIC;
    say(c, theme.text, tr(l->way[top] < .45 ? "analysis.mixed.long" : top == FLOW_CALM ? "analysis.calm.long" : top == FLOW_FIRM ? "analysis.firm.long" : "analysis.dynamic.long"));
    Rect row = cut_top(c, dp(112));
    rose(cut_left(&row, dp(112)), l);
    cut_left(&row, dp(12));
    draw_text(cut_top(&row, dp(ROW_H)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("analysis.main"));
    for (int i = 0; i < l->mains; i++) {
        snprintf(s, sizeof s, "%.0f\xC2\xB0", l->main[i].angle >= 179.5 ? 0 : l->main[i].angle);
        Rect one = cut_top(&row, dp(ROW_H));
        draw_text(cut_left(&one, dp(44)), ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, s);
        snprintf(s, sizeof s, "%d %%", percent(l->main[i].part));
        draw_text(one, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.muted, s);
    }
    if (!l->mains) draw_text(cut_top(&row, dp(ROW_H)), ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, tr("analysis.main.none"));
    cut_top(c, dp(8));
    for (int i = 0; i < FLOWS; i++) meter(c, tr(way[i]), l->way[i], insight_way[i]);
    meter(c, tr("analysis.order"), l->order, 0);
    cut_top(c, dp(8));
    if (l->meet) {
        bool in_ = l->x >= 0 && l->x <= 1 && l->y >= 0 && l->y <= 1;
        snprintf(s, sizeof s, "%s %d %%", tr(in_ ? "analysis.meet" : "analysis.meet.out"), percent(l->part));
        say(c, theme.text, s);
    } else say(c, theme.text, tr("analysis.meet.none"));
    note(c, tr("analysis.lines.hint"));
}

/* ---- the colours ---- */

static void strip(Rect *c, const char *name, const Colors *o, bool pull)
{
    Rect row = cut_top(c, dp(ROW_H)), at = cut_left(&row, dp(52));
    draw_text(at, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, name);
    double sum = 0, all = 0;
    for (int i = 0; i < o->n; i++) all += pull ? o->tone[i].pull : o->tone[i].area;
    for (int i = 0; i < o->n && all > 0; i++) {
        double a = sum / all;
        sum += pull ? o->tone[i].pull : o->tone[i].area;
        Rect r = { floorf(row.x0 + rect_w(row) * (float)a), row.y0 + dp(3), floorf(row.x0 + rect_w(row) * (float)(sum / all)) - 1, row.y1 - dp(3) };
        if (r.x1 > r.x0) draw_rect(r, dp(2), o->tone[i].rgb);
    }
}

static void wheel(Rect r, const Colors *o)
{
    float x = floorf((r.x0 + r.x1) / 2), y = floorf((r.y0 + r.y1) / 2), k = floorf(fmin2(rect_w(r), rect_h(r)) / 2), in_ = k - dp(9), turn[HARMONY_MOST];
    draw_hue_ring(x, y, k, dp(6));
    int n = o->hues ? harmony_turns(o->harmony, turn) : 0;
    for (int i = 0; i < n; i++) {
        float a = ((float)o->turn[WHEEL_HSV] + turn[i]) * 2 * IRO_PI;
        draw_line(x, y, x + sinf(a) * in_, y - cosf(a) * in_, dp(1.5f), theme.press);
    }
    for (int i = o->n - 1; i >= 0; i--) {
        const Tone *t = &o->tone[i];
        if (t->role == ROLE_NEUTRAL) continue;
        float a = (float)t->hue[WHEEL_HSV] * 2 * IRO_PI, far_ = in_ * fclamp(hypotf(t->lab[1], t->lab[2]) / .26f, .15f, .92f), s = dp(4) + dp(5) * sqrtf((float)t->area);
        float px = x + sinf(a) * far_, py = y - cosf(a) * far_;
        draw_rect((Rect){ px - s - 1, py - s - 1, px + s + 1, py + s + 1 }, s + 1, t->fits >= 2 ? 0x90000000 : 0xFFFFFFFF);
        draw_rect((Rect){ px - s, py - s, px + s, py + s }, s, t->rgb);
    }
}

static void tone(Rect *c, const Tone *t, int i, const Colors *o)
{
    char s[512], key[48], area[16], pull[16];
    Rect row = cut_top(c, dp(26));
    u32 id = ui_id("tone", i);
    bool on = insight.tone == t->rgb;
    Act a = ui_act(id, row);
    if (on || a.hot) draw_rect(row, dp(3), on ? theme.press : theme.hover);
    if (a.hot) ui_set_cursor(CURSOR_HAND);
    if (a.clicked) {
        insight.tone = on ? 0 : t->rgb;
        if (!on) insight.over = true;
        ui_dirty_all();
    }
    Rect sw = cut_left(&row, dp(30));
    draw_rect(rect_inset(sw, dp(4)), dp(3), t->rgb);
    part_text(area, t->area);
    part_text(pull, t->pull);
    snprintf(s, sizeof s, "%s \xE2\x86\x92 %s", area, pull);
    draw_text(cut_right(&row, dp(92)), ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
    snprintf(key, sizeof key, "analysis.role.%s", role_ids[t->role]);
    draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, tr(key));
    if (!on) return;
    cut_top(c, dp(ROW_GAP));
    Rect in_ = *c;
    in_.x0 += dp(4);
    float y = in_.y0;
    snprintf(key, sizeof key, "analysis.why.%s", role_ids[t->role]);
    note(&in_, tr(key));
    if (t->role != ROLE_NEUTRAL) { snprintf(s, sizeof s, "#%06X  \xC2\xB7  %s %d / %d", (unsigned)(t->rgb & 0xFFFFFF), tr("analysis.wheels"), t->fits, WHEELS); note(&in_, s); }
    if (t->twin >= 0) { snprintf(s, sizeof s, "%s #%06X", tr("analysis.twin"), (unsigned)(o->tone[t->twin].rgb & 0xFFFFFF)); note(&in_, s); }
    if (t->better != t->rgb) {
        Rect b = cut_top(&in_, dp(ROW_H)), pick = cut_left(&b, dp(30));
        u32 bid = ui_id("better", i);
        Act p = ui_act(bid, pick);
        draw_rect(rect_inset(pick, p.hot ? dp(1) : dp(2)), dp(3), t->better);
        if (p.hot) { ui_set_cursor(CURSOR_HAND); ui_tip(bid, pick, tr("swatch.take")); }
        if (p.pressed) color_set_rgb(t->better);
        cut_left(&b, dp(6));
        snprintf(s, sizeof s, "%s #%06X", tr("analysis.better"), (unsigned)(t->better & 0xFFFFFF));
        draw_text(b, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, s);
    }
    cut_top(c, in_.y0 - y + dp(6));
}

static void colors(Rect *c, const Colors *o)
{
    char s[256], key[40];
    if (!o->n) { say(c, theme.text, tr("analysis.no.colors")); return; }
    if (!o->hues) say(c, theme.text, tr("analysis.greys"));
    else {
        snprintf(key, sizeof key, "harmony.%s", harmony_ids[o->harmony]);
        snprintf(s, sizeof s, "%s: %s, %d %%", tr("analysis.harmony"), tr(key), percent(o->fit));
        say(c, theme.text, s);
        note(c, tr(o->inside >= .85 ? "analysis.on.track" : o->inside >= .6 ? "analysis.nearly" : "analysis.scattered"));
    }
    strip(c, tr("analysis.area"), o, false);
    strip(c, tr("analysis.pull"), o, true);
    cut_top(c, dp(8));
    if (o->hues) {
        Rect row = cut_top(c, dp(120));
        wheel(cut_left(&row, dp(120)), o);
        cut_left(&row, dp(12));
        snprintf(s, sizeof s, "%s\n%d %% \xE2\x80\x93 %d %%", tr("analysis.range"), percent(o->dark), percent(o->light));
        cut_top(&row, draw_paragraph(row, TEXT_SMALL, theme.text, s, true) + dp(10));
        snprintf(s, sizeof s, "%s\n%d %% / %d %%", tr("analysis.warm"), percent(o->warm), 100 - percent(o->warm));
        draw_paragraph(row, TEXT_SMALL, theme.text, s, true);
        cut_top(c, dp(8));
    }
    head(c, "analysis.each");
    for (int i = 0; i < o->n; i++) tone(c, &o->tone[i], i, o);
    cut_top(c, dp(6));
    if (button(ui_id("save", 0), cut_top(c, dp(BUTTON_H)), tr("analysis.save"), BUTTON_PLAIN, true)) {
        u32 rgb[TONES];
        for (int i = 0; i < o->n; i++) rgb[i] = o->tone[i].rgb;
        swatches_keep(project_current(), tr("analysis.palette"), rgb, o->n);
        swatches.on = true;
        ui_dirty_all();
    }
    cut_top(c, dp(8));
    note(c, tr("analysis.colors.hint"));
}

/* ---- */

static void draw(Rect r, void *user)
{
    (void)user;
    const Canvas *cv = project_canvas();
    if (!cv) return;
    const char *names[INSIGHTS];
    char key[32];
    for (int i = 0; i < INSIGHTS; i++) { snprintf(key, sizeof key, "analysis.%s", insight_ids[i]); names[i] = tr(key); }
    Rect top = rect_inset(r, dp(8));
    if (segments(ui_id("kind", 0), cut_top(&top, dp(ROW_H)), names, INSIGHTS, &insight.kind, 0)) ui_dirty_all();
    cut_top(&top, dp(ROW_GAP));
    if (toggle(ui_id("over", 0), cut_top(&top, dp(ROW_H)), tr("analysis.over"), &insight.over)) ui_dirty_all();
    cut_top(&top, dp(ROW_GAP));
    Rect view = { r.x0, top.y0, r.x1, r.y1 };
    const Study *s = insight_study(cv);
    if (!s) return;
    Rect c = scroll_begin(ui_id("all", 0), view, &scroll);
    c.x0 += dp(8);
    c.x1 -= dp(8);
    float y = c.y0;
    if (insight.kind == INSIGHT_WEIGHT) weight(&c, &s->weight);
    else if (insight.kind == INSIGHT_LINES) lines(&c, &s->lines);
    else colors(&c, &s->colors);
    scroll_end(ui_id("all", 0), view, &scroll, c.y0 - y + dp(8));
}

static void visible(bool on) { insight.watched = on; }

void panel_analysis_register(void)
{
    panel_add(&(Panel){ .id = "analysis", .works = true, .title = "panel.analysis", .icon = "analysis", .home = HOME_BESIDE, .size = 290, .draw = draw, .visible = visible });
}
