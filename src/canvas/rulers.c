#include "canvas/rulers.h"
#include "core/str.h"
#include "doc/edit.h"
#include "ui/menu.h"

double ruler_step(Unit u, double k, double least, int *parts)
{
    double step = 1;
    int lead = 1;
    if (u == UNIT_IN && k >= least) {
        while (step * k / 2 >= least && step > 1. / 16) step /= 2;
        *parts = step * k / 4 >= least / 12 ? 4 : 2;
        return step;
    }
    while (step * k >= least * 10 && step > 1e-3) step /= 10;
    while (step * k < least) {
        lead = lead == 1 ? 2 : lead == 2 ? 5 : 1;
        step *= lead == 5 ? 2.5 : 2;
    }
    if (u == UNIT_PX && step < 1) { step = 1; lead = 1; }
    static const int by[3][3] = { { 10, 5, 2 }, { 4, 2, 1 }, { 5, 1, 1 } };
    const int *b = by[lead == 1 ? 0 : lead == 2 ? 1 : 2];
    *parts = 1;
    for (int i = 0; i < 3; i++) {
        double part = step / b[i];
        if (part * k < least / 12 || (u == UNIT_PX && part < 1)) continue;
        *parts = b[i];
        break;
    }
    return step;
}

static void number(char *s, size_t cap, double v)
{
    snprintf(s, cap, "%.3f", v);
    char *e = s + strlen(s) - 1;
    while (*e == '0') *e-- = 0;
    if (*e == '.') *e = 0;
    if (!strcmp(s, "-0")) str_copy(s, cap, "0");
}

/* What it measures is where it crosses the lines of the picture: those of x or, when the view is turned
   so far, those of y. k: pixels of the picture in a unit. */
static void ruler(Rect r, bool across, double k, Unit u)
{
    float a = across ? r.x0 : r.y0, b = across ? r.x1 : r.y1, side = across ? r.y1 : r.x1;
    const View *v = &view_now;
    bool of_x = across == (fabsf(v->c) >= fabsf(v->s) - 1e-6f);
    float at0 = across ? of_x ? view_back_x(a, side) : view_back_y(a, side) : of_x ? view_back_x(side, a) : view_back_y(side, a);
    float per = of_x ? (across ? v->c : v->s) / (v->zoom * v->ax) : (across ? -v->s : v->c) / v->zoom;      /* of the picture, for each pixel of the window */
    float zero = a - at0 / per;
    k /= per;
    bool back = k < 0;                  /* it counts the other way */
    k = fabs(k);
    int parts;
    double step = ruler_step(u, k, dp(56), &parts), part = step / parts;
    u32 line = color_alpha(theme.muted, .55f);
    char s[32];
    clip_push(r);
    for (long i = (long)floor((a - zero) / (part * k)) - parts; ; i++) {
        float at = floorf(zero + (float)((double)i * part * k) + .5f);
        if (at > b) break;
        bool full = i % parts == 0;
        float len = full ? dp(RULER) : i % parts * 2 == 0 || (parts == 4 && i % 2 == 0) ? dp(5) : dp(3);
        draw_rect(across ? (Rect){ at, side - len, at + 1, side } : (Rect){ side - len, at, side, at + 1 }, 0, line);
        if (!full) continue;
        number(s, sizeof s, (double)(back ? -(i / parts) : i / parts) * step);
        if (across) { draw_text((Rect){ at + dp(3), r.y0, at + dp(60), r.y0 + dp(11) }, ALIGN_LEFT, FONT_REGULAR, 9, theme.muted, s); continue; }
        float y = at + dp(1);
        for (const char *p = s; *p; p++, y += dp(8)) draw_text((Rect){ r.x0, y, r.x0 + dp(10), y + dp(10) }, ALIGN_CENTER, FONT_REGULAR, 9, theme.muted, (char[2]){ *p, 0 });
    }
    float m = floorf(across ? in.x : in.y);         /* where the pointer is */
    if (in.inside && m >= a && m < b) draw_rect(across ? (Rect){ m, r.y0, m + 1, r.y1 } : (Rect){ r.x0, m, r.x1, m + 1 }, 0, theme.accent);
    clip_pop();
}

static void choose(void *u)
{
    const Project *p = project_current();
    if (p) edit_do((Edit){ .kind = EDIT_PROJECT, .a = (int)p->mode, .b = (int)p->print, .c = (int)(intptr_t)u, .v = p->dpi });
}

void rulers_draw(const Project *p, Rect top, Rect left, Rect corner)
{
    double k = unit_px(p->unit, p->dpi);
    draw_rect(top, 0, theme.surface);
    draw_rect(left, 0, theme.surface);
    ruler(top, true, k, p->unit);
    ruler(left, false, k, p->unit);
    Act a = ui_act(ui_id("unit", 0), corner);
    draw_rect(corner, 0, a.hot ? theme.hover : theme.raised);
    draw_text(corner, ALIGN_CENTER, FONT_REGULAR, 9, theme.text, unit_names[p->unit]);
    if (!a.clicked && !a.menu) return;
    MenuItem m[UNIT_COUNT] = { 0 };
    for (int i = 0; i < UNIT_COUNT; i++) {
        str_copy(m[i].label, sizeof m[i].label, unit_names[i]);
        m[i].checked = i == (int)p->unit;
        m[i].run = choose;
        m[i].user = (void *)(intptr_t)i;
    }
    menu_open(m, UNIT_COUNT, corner);
}
