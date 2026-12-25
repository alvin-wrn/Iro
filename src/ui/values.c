#include "ui/values.h"
#include "core/str.h"
#include "i18n/lang.h"

#define FIELD 50.f                      /* that of a number, in dp */
#define BETWEEN 12.f                    /* two in a row */

static VEC(char *) folded;

static int find(const char *key) { for (int i = 0; i < folded.n; i++) if (!strcmp(folded.v[i], key)) return i; return -1; }
int sections_folded(void) { return folded.n; }
const char *section_folded(int i) { return folded.v[i]; }

void section_fold(const char *key, bool on)
{
    int i = find(key);
    if (on && i < 0) vec_push(&folded, mem_strdup(key));
    if (!on && i >= 0) { mem_free(folded.v[i]); vec_remove(&folded, i); }
}

bool section(Rect *c, const char *key)
{
    cut_top(c, dp(SECTION_GAP));
    Rect r = cut_top(c, dp(18));
    bool closed = find(key) >= 0;
    Act a = ui_act(ui_id(key, 0x5EC), r);
    if (a.clicked) { section_fold(key, closed = !closed); ui_dirty_all(); }
    Rect t = r;
    draw_icon(cut_right(&t, dp(14)), closed ? "chevron-right" : "chevron", 11, a.hot ? theme.text : theme.muted);
    draw_text(t, ALIGN_LEFT, FONT_STRONG, TEXT_SMALL, theme.text, tr(key));
    if (!closed) cut_top(c, dp(ROW_GAP));
    return !closed;
}

Values values(Rect *c, int most)
{
    int n = (int)((rect_w(*c) + dp(BETWEEN)) / dp(96 + BETWEEN));
    return (Values){ .c = c, .cols = iclamp(n, 1, most) };
}

Rect value_place(Values *f, const char *label)
{
    float w = floorf((rect_w(*f->c) - dp(BETWEEN) * (float)(f->cols - 1)) / (float)f->cols);
    bool all = f->cols == 1 || text_dp(FONT_REGULAR, TEXT_SMALL, label) + dp(FIELD + 3) > w;
    if (all || !f->at) { f->row = cut_top(f->c, dp(ROW_H)); cut_top(f->c, dp(ROW_GAP)); f->at = 0; }
    if (all) return f->row;
    Rect r = f->row;
    r.x0 += (float)f->at * (w + dp(BETWEEN));
    r.x1 = r.x0 + w;
    f->at = (f->at + 1) % f->cols;
    return r;
}

static int places(bool whole, double v) { return !whole ? 2 : v == floor(v) ? 0 : 1; }

static bool put(u32 id, Rect name, Rect r, const char *label, double *v, double lo, double hi, bool grows, const char *unit)
{
    bool whole = hi - lo > 20;
    double before = *v, step = whole ? 1 : (hi - lo) / 200;
    field_name(name, label);
    field_pull(id, r, v, lo, hi, step, whole ? 1 : step / 10, grows);
    if (ui_over(r) && in.wheel != 0 && in.ctrl && ui_focus() != id) {
        double n = *v + in.wheel * (whole ? 1 : (hi - lo) / 100) * (in.shift ? 10 : 1);
        *v = n < lo ? lo : n > hi ? hi : n;
        in.wheel = 0;
    }
    char s[48];
    snprintf(s, sizeof s, "%.*f%s", places(whole, *v), *v, unit);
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

bool value_field(u32 id, Rect r, const char *label, double *v, double lo, double hi, bool grows, const char *unit)
{
    char s[48];
    r.y1 = fmin2(r.y1, r.y0 + dp(ROW_H));
    snprintf(s, sizeof s, "%.*f%s", places(hi - lo > 20, *v), *v, unit);
    float w = fmin2(rect_w(r) * .7f, fmax2(dp(FIELD), text_dp(FONT_REGULAR, TEXT_BODY, s) + dp(16)));       /* a large number is seen whole */
    Rect at = cut_right(&r, floorf(w));
    cut_right(&r, dp(3));
    return put(id, r, at, label, v, lo, hi, grows, unit);
}

bool value_short(u32 id, Rect r, const char *label, float name, double *v, double lo, double hi, const char *unit)
{
    Rect l = cut_left(&r, dp(name));
    return put(id, l, r, label, v, lo, hi, false, unit);
}

bool value_next(Values *f, u32 id, const char *label, double *v, double lo, double hi, bool grows, const char *unit)
{
    return value_field(id, value_place(f, label), label, v, lo, hi, grows, unit);
}
