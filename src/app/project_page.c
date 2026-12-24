#include "app/project_page.h"
#include "i18n/lang.h"
#include "ui/widgets.h"

static double most(const Page *p) { return CANVAS_MOST / unit_px(p->unit, p->dpi); }
static double least(const Page *p) { return p->unit == UNIT_PX ? 1 : .01; }

bool page_unit(Rect *c, Page *p, float label)
{
    static const char *const keys[UNIT_COUNT] = { "unit.px", "unit.mm", "unit.cm", "unit.in", "unit.pt", "unit.pc" };
    const char *names[UNIT_COUNT];
    for (int i = 0; i < UNIT_COUNT; i++) names[i] = tr(keys[i]);
    int unit = (int)p->unit;
    if (!dropdown(ui_id("unit", 0), labelled(c, tr("size.unit"), label), names, UNIT_COUNT, NULL, &unit)) return false;
    double k = unit_px(p->unit, p->dpi) / unit_px((Unit)unit, p->dpi);
    p->unit = (Unit)unit;
    p->w *= k;
    p->h *= k;
    return true;
}

bool page_size(Rect *c, Page *p)
{
    int d = unit_decimals(p->unit);
    double w = p->w, h = p->h;
    bool hit = false;
    Rect r = cut_top(c, dp(ROW_H));
    cut_top(c, dp(ROW_GAP + 2));
    Rect turn = cut_right(&r, dp(ROW_H));
    cut_right(&r, dp(2));
    float half = floorf((rect_w(r) - dp(ROW_H + 8)) / 2);
    Rect x = cut_left(&r, half), link = cut_left(&r, dp(ROW_H + 8)), y = r;
    draw_text(cut_left(&x, dp(18)), ALIGN_LEFT, FONT_STRONG, TEXT_BODY, theme.muted, "X");
    draw_text(cut_left(&y, dp(18)), ALIGN_LEFT, FONT_STRONG, TEXT_BODY, theme.muted, "Y");
    if (number_field(ui_id("w", 0), x, &w, least(p), most(p), d, unit_names[p->unit])) { p->w = w; if (p->keep) p->h = fmin(most(p), w / p->ratio); hit = true; }
    if (number_field(ui_id("h", 0), y, &h, least(p), most(p), d, unit_names[p->unit])) { p->h = h; if (p->keep) p->w = fmin(most(p), h * p->ratio); hit = true; }
    if (icon_button(ui_id("keep", 0), rect_inset(link, dp(4)), "link", tr("size.keep"), p->keep)) { p->keep = !p->keep; p->ratio = p->w / p->h; }
    if (icon_button(ui_id("turn", 0), turn, "swap", tr("size.swap"), false)) {
        double t = p->w;
        p->w = p->h;
        p->h = t;
        p->ratio = 1 / p->ratio;
        hit = true;
    }
    return hit;
}

/* "16:9" when there is a short way to say it, or "2.39:1". */
static void proportion(double w, double h, char *out, size_t cap)
{
    for (int b = 1; b <= 20; b++) {
        double a = w / h * b;
        if (a >= 1 && a <= 21 && fabs(a - floor(a + .5)) < .004 * b / 4) { snprintf(out, cap, "%.0f:%d", a, b); return; }
    }
    if (w >= h) snprintf(out, cap, "%.2f:1", w / h); else snprintf(out, cap, "1:%.2f", h / w);
}

bool page_shape(Rect r, Page *p, u32 paper)
{
    static struct { double w, h, k; float x, y; int which; } from;
    double unit = unit_px(p->unit, p->dpi);
    bool hit = false;
    draw_rect(r, dp(4), theme.window);
    Rect text = cut_bottom(&r, dp(20)), room = rect_inset(r, dp(10));
    /* the scale stays while an edge is pulled, so that it goes with the mouse */
    double fit = fmin(rect_w(room) / (p->w * unit * p->aspect), rect_h(room) / (p->h * unit));
    for (int i = 0; i < 3; i++) if (ui_active() == ui_id("pull", i)) fit = fmin(fit, from.k);
    float w = fmax2(2, (float)(p->w * unit * p->aspect * fit)), h = fmax2(2, (float)(p->h * unit * fit));
    float cx = (room.x0 + room.x1) / 2, cy = (room.y0 + room.y1) / 2;
    Rect page = rect_round(rect(cx - w / 2, cy - h / 2, w, h));
    if (paper) draw_rect(page, 0, paper); else draw_checker(page, dp(6));

    float g = dp(6);
    const Rect zones[3] = { { page.x1 - g, page.y1 - g, page.x1 + g, page.y1 + g },
                            { page.x1 - g / 2, page.y0, page.x1 + g, page.y1 - g },
                            { page.x0, page.y1 - g / 2, page.x1 - g, page.y1 + g } };
    static const Cursor cursors[3] = { CURSOR_MOVE, CURSOR_WE, CURSOR_NS };
    for (int i = 0; i < 3; i++) {
        Act a = ui_act(ui_id("pull", i), zones[i]);
        if (a.hot || a.held) ui_set_cursor(cursors[i]);
        if (a.pressed) { from.w = p->w; from.h = p->h; from.k = fit; from.x = in.x; from.y = in.y; }
        if (a.held && (in.x != from.x || in.y != from.y)) {
            double dx = i == 2 ? 0 : 2 * (in.x - from.x) / from.k / p->aspect / unit, dy = i == 1 ? 0 : 2 * (in.y - from.y) / from.k / unit;
            double nw = from.w + dx, nh = from.h + dy, ten = pow(10, unit_decimals(p->unit)), lo = least(p), hi = most(p);
            if (p->keep) { double s = i == 2 ? nh / from.h : i == 1 ? nw / from.w : fmax(nw / from.w, nh / from.h); nw = from.w * s; nh = from.h * s; }
            double grip = fmax(lo, dp(10) / from.k / unit);          /* never so thin that it cannot be held again */
            nw = i == 2 && !p->keep ? from.w : fmin(hi, fmax(fmin(grip, from.w), floor(nw * ten + .5) / ten));
            nh = i == 1 && !p->keep ? from.h : fmin(hi, fmax(fmin(grip, from.h), floor(nh * ten + .5) / ten));
            if (nw != p->w || nh != p->h) { p->w = nw; p->h = nh; hit = true; ui_dirty_all(); }
        }
        if (a.clicked) ui_dirty_all();              /* it takes all the room again */
        float s = dp(i ? 3 : 4), mx = i == 2 ? cx : page.x1, my = i == 1 ? cy : page.y1;
        draw_rect(rect(floorf(mx - s), floorf(my - s), s * 2, s * 2), s, a.hot || a.held ? theme.text : theme.accent);
    }
    char s[96], ratio[24];
    int pw = iclamp((int)(p->w * unit + .5), 1, CANVAS_MOST), ph = iclamp((int)(p->h * unit + .5), 1, CANVAS_MOST);
    proportion(p->w * p->aspect, p->h, ratio, sizeof ratio);
    snprintf(s, sizeof s, "%s   \xC2\xB7   %d \xC3\x97 %d px   \xC2\xB7   %.2f Mpx", ratio, pw, ph, (double)pw * ph / 1e6);
    draw_text(text, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, s);
    return hit;
}