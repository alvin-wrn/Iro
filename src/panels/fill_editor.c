#include "panels/fill_editor.h"
#include "panels/fx_props.h"
#include "doc/blend.h"
#include "doc/fill.h"
#include "dock/dock.h"
#include "doc/document.h"
#include "i18n/lang.h"
#include "tools/color.h"
#include "ui/relief.h"
#include "ui/values.h"

static struct { u32 layer; int fx, stop; } chosen = { .stop = -1 };
static bool recolor, moving;

static void follow_color(void)
{
    const Canvas *c = project_canvas();
    if (c && chosen.stop >= 0 && canvas_layer(c)->id == chosen.layer && fx_picked(c) == chosen.fx && dock_is_visible("tool-options")) recolor = true;
}

static void pick(const Fx *f, int i)
{
    chosen.stop = i;
    if (i >= 0) color_set_rgb(f->point[i].color | 0xFF000000);
    recolor = false;
    color_on_change(follow_color);
    ui_dirty_all();
}

static void take_out(Fx *f, int i)
{
    if (f->points < 2) return;
    memmove(f->point + i, f->point + i + 1, (size_t)(f->points - i - 1) * sizeof *f->point);
    f->points--;
    memset(&f->point[f->points], 0, sizeof *f->point);
    if (chosen.stop >= f->points) chosen.stop = f->points - 1;
}

/* The way from the first end to the last. A click puts a stop there; it is dragged, and the right button removes it. */
static bool bar(Rect r, Fx *f, int i, bool *dragged)
{
    bool changed = false;
    float ends = dp(7), x0 = r.x0 + ends, wide = rect_w(r) - 2 * ends, my = floorf((r.y0 + r.y1) / 2);
    Rect line = { r.x0, my - dp(7), r.x1, my + dp(7) };
    Act a = ui_act(ui_id("fill bar", i), r);
    int hit = -1;
    float best = dp(9);
    for (int k = 0; k < f->points; k++) { float d = fabsf(x0 + f->point[k].x * wide - in.x); if (d < best || (d == best && k == chosen.stop)) { best = d; hit = k; } }
    if (a.pressed) {
        moving = false;
        if (hit >= 0 && in.alt && chosen.stop >= 0 && chosen.stop < f->points) {
            f->point[chosen.stop].color = f->point[hit].color;
            pick(f, chosen.stop);
            return true;
        }
        if (hit < 0) {
            float own[4], t = fclamp((in.x - x0) / wide, 0, 1);
            HaloPoint p = { t, 0, 0, 0 };
            fill_at(f, t, own);         /* as it is seen there, so that nothing changes until it is given another */
            for (int k = 0; k < 4; k++) p.color |= (u32)(own[k] * 255 + .5f) << 8 * k;
            hit = fill_add(f, p);
            changed = hit >= 0;
        }
        if (hit >= 0) pick(f, hit);
    }
    if (a.held && chosen.stop >= 0 && chosen.stop < f->points) {
        float to = fclamp((in.x - x0) / wide, 0, 1);
        moving |= fabsf(x0 + f->point[chosen.stop].x * wide - in.x) > dp(3);
        if (moving && to != f->point[chosen.stop].x) {
            HaloPoint p = f->point[chosen.stop];
            p.x = to;
            memmove(f->point + chosen.stop, f->point + chosen.stop + 1, (size_t)(f->points - chosen.stop - 1) * sizeof *f->point);
            f->points--;
            chosen.stop = fill_add(f, p);
            changed = *dragged = true;
        }
    }
    if (a.menu && hit >= 0 && f->points > 1) { take_out(f, hit); changed = true; }
    if (a.hot) ui_set_cursor(hit >= 0 ? CURSOR_WE : CURSOR_CROSS);
    int cells = imax(1, (int)(rect_w(line) / dp(2)));
    for (int k = 0; k < cells; k++) {
        float at = line.x0 + (float)k * rect_w(line) / (float)cells, next = line.x0 + (float)(k + 1) * rect_w(line) / (float)cells, own[4];
        fill_at(f, fclamp(((at + next) / 2 - x0) / wide, 0, 1), own);
        u32 c = 0xFF000000u;
        for (int q = 0; q < 3; q++) c |= (u32)(own[q] * 255 + .5f) << 8 * q;
        for (int q = 0; q < 2; q++) draw_rect((Rect){ floorf(at), q ? my : line.y0, floorf(next), q ? line.y1 : my }, 0, color_mix(((int)(at / dp(7)) + q) & 1 ? theme.checker_a : theme.checker_b, c, own[3]));
    }
    for (int pass = 0; pass < 2; pass++) for (int k = 0; k < f->points; k++) if ((k == chosen.stop) == pass) relief_knob(x0 + f->point[k].x * wide, my, dp(k == hit && a.hot ? 7 : 6), f->point[k].color, k == chosen.stop, 1);
    return changed;
}

/* The colour of the stop in hand, and the rest of it. */
static bool stop_row(Rect *c, Fx *f, int i, bool alone, bool *dragged)
{
    bool changed = false;
    HaloPoint *p = &f->point[chosen.stop];
    if (recolor) {
        u32 to = (p->color & 0xFF000000) | (color_rgb() & 0xFFFFFF);
        recolor = false;
        if (to != p->color) { p->color = to; changed = *dragged = true; }
    }
    Rect row = cut_top(c, dp(ROW_H)), sw = cut_left(&row, dp(ROW_H));
    Act a = ui_act(ui_id("fill ink", i), sw);
    draw_rect(sw, dp(3), a.hot ? theme.text : theme.raised);
    draw_rect(rect_inset(sw, dp(2)), dp(2), p->color | 0xFF000000);
    if (a.hot) ui_tip(ui_id("fill ink", i), sw, tr("halo.color.hint"));
    if (a.clicked) { color_set_rgb(p->color | 0xFF000000); dock_open("color"); }
    cut_left(&row, dp(ROW_GAP));
    if (!alone) {
        if (small_button(ui_id("fill remove", i), cut_right(&row, dp(ROW_H)), "clear", tr("halo.remove"), f->points > 1)) { take_out(f, chosen.stop); return true; }
        if (icon_button(ui_id("fill flip", i), cut_right(&row, dp(ROW_H)), "flip-h", tr("fill.flip"), false)) {
            Fx was = *f;
            for (int k = 0; k < f->points; k++) { f->point[k] = was.point[f->points - 1 - k]; f->point[k].x = 1 - f->point[k].x; }
            chosen.stop = f->points - 1 - chosen.stop;
            changed = true;
        }
        p = &f->point[chosen.stop];
        cut_right(&row, dp(ROW_GAP));
    }
    double o = (double)(p->color >> 24) / 2.55;
    if (value_field(ui_id("fill strength", i), cut_left(&row, fmin2(rect_w(row), dp(118))), tr("halo.opacity"), &o, 0, 100, false, " %")) { p->color = (p->color & 0xFFFFFF) | (u32)(o * 2.55 + .5) << 24; changed = *dragged = true; }
    return changed;
}

static bool place(Values *flow, Fx *f, int i)
{
    HaloPoint q = f->point[chosen.stop];
    double at = q.x * 100.;
    if (!value_next(flow, ui_id("fill at", i), tr("fill.at"), &at, 0, 100, false, " %")) return false;
    q.x = (float)at / 100;
    memmove(f->point + chosen.stop, f->point + chosen.stop + 1, (size_t)(f->points - chosen.stop - 1) * sizeof *f->point);
    f->points--;
    chosen.stop = fill_add(f, q);
    return true;
}

static bool one_of(Rect *c, Fx *f, int i, int value)
{
    int n, now = (int)f->v[value];
    const char *const *ids = fx_words(FX_FILL, value, &n), *names[BLEND_COUNT];
    u8 groups[BLEND_COUNT];
    char key[48];
    for (int k = 0; k < n; k++) {
        snprintf(key, sizeof key, value == FILL_BLEND ? "blend.%s" : "fill.%s", ids[k]);
        names[k] = tr(key);
        groups[k] = value == FILL_BLEND ? (u8)blend_group((Blend)k) : 0;
    }
    snprintf(key, sizeof key, "fx.fill.%s", fx_info[FX_FILL].value[value].id);
    if (!dropdown(ui_id("fill one", i * 8 + value), labelled(c, tr(key), 76), names, n, value == FILL_BLEND ? groups : NULL, &now)) return false;
    f->v[value] = (float)now;
    return true;
}

bool fill_editor(Rect *c, Fx *f, int i, u32 layer, bool *dragged)
{
    if (chosen.layer != layer || chosen.fx != i || chosen.stop < 0 || chosen.stop >= f->points) { chosen.layer = layer; chosen.fx = i; pick(f, 0); }
    bool changed = one_of(c, f, i, FILL_SHAPE), solid = (FillShape)f->v[FILL_SHAPE] == FILL_SOLID;
    if (solid && chosen.stop) pick(f, 0);
    if (!solid) {
        changed |= one_of(c, f, i, FILL_FRAME);
        cut_top(c, dp(ROW_GAP));
        changed |= bar(cut_top(c, dp(20)), f, i, dragged);
        cut_top(c, dp(ROW_GAP));
    }
    changed |= stop_row(c, f, i, solid, dragged);
    cut_top(c, dp(ROW_GAP));
    if (!solid) {
        Values flow = values(c, 2);
        if (place(&flow, f, i)) changed = *dragged = true;
        for (int k = FILL_ANGLE; k <= FILL_Y; k++) {
            const FxValue *v = &fx_info[FX_FILL].value[k];
            char key[48];
            double d = f->v[k];
            if ((k == FILL_ANGLE && (FillShape)f->v[FILL_SHAPE] == FILL_RADIAL) || (k == FILL_SCALE && (FillShape)f->v[FILL_SHAPE] == FILL_CONIC)) continue;
            snprintf(key, sizeof key, "fx.fill.%s", v->id);
            if (value_next(&flow, ui_id("fill value", i * 16 + k), tr(key), &d, v->lo, v->hi, v->curve > 1, v->unit)) { f->v[k] = (float)d; changed = *dragged = true; }
        }
    }
    if (section(c, "halo.joins")) {
        double d = f->v[FILL_OPACITY];
        changed |= one_of(c, f, i, FILL_BLEND);
        Values flow = values(c, 2);
        /* a solid one has its own up there */
        if ((!solid || d != 100) && value_next(&flow, ui_id("fill opacity", i), tr("fx.fill.opacity"), &d, 0, 100, false, " %")) { f->v[FILL_OPACITY] = (float)d; changed = *dragged = true; }
    }
    return changed;
}
