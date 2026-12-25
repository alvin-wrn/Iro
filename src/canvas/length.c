#include "canvas/length.h"
#include "canvas/assist.h"
#include "ui/widgets.h"

void length_text(const Project *p, double px, double whole, char *out, size_t cap)
{
    bool part = assist.percent && whole > 0;
    double v = part ? px * 100 / whole : px / unit_px(p->unit, p->dpi);
    char s[48];
    snprintf(s, sizeof s, "%.*f", part ? 3 : imax(2, unit_decimals(p->unit)), v);
    char *e = s + strlen(s) - 1;
    while (*e == '0') *e-- = 0;         /* 12.50 is 12.5 */
    if (*e == '.') *e = 0;
    snprintf(out, cap, "%s %s", strcmp(s, "-0") ? s : "0", part ? "%" : unit_names[p->unit]);
}

bool length_field(u32 id, Rect r, const Project *p, double *px, double whole, double lo, double hi)
{
    char s[64];
    double before = *px, to;
    field_drag(id, r, px, lo, hi, assist.percent ? whole / 1000 : field_step(unit_decimals(p->unit)) * unit_px(p->unit, p->dpi));
    length_text(p, *px, whole, s, sizeof s);
    if (ui_over(r) && in.wheel != 0 && in.ctrl && ui_focus() != id) {
        *px = fmin(hi, fmax(lo, *px + in.wheel * (in.shift ? 10 : 1) * (assist.percent ? whole / 100 : unit_px(p->unit, p->dpi))));
        in.wheel = 0;
    }
    if (typed_number(id, r, s, sizeof s, ALIGN_LEFT) && unit_read(s, p->unit, p->dpi, whole, assist.percent, &to)) *px = fmin(hi, fmax(lo, to));
    if (*px == before) return false;
    ui_dirty_all();
    return true;
}

void length_switch(u32 id, Rect r, const Project *p)
{
    const char *names[2] = { unit_names[p->unit], "%" };
    int v = assist.percent;
    if (segments(id, r, names, 2, &v, 0)) { assist.percent = v != 0; ui_dirty_all(); }
}
