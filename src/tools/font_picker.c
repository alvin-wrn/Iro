#include "tools/font_picker.h"
#include "core/str.h"
#include "i18n/lang.h"
#include "platform/win.h"
#include "ui/dialog.h"
#include "ui/widgets.h"

#define ROW 26.f

static char family[96], style[64], search[64];
static void (*chosen)(const FontFace *);
static Scroll scroll;
static bool show_it;            /* bring the one in use into sight */

const FontFace *font_like(const char *of, const char *like)
{
    const FontList *l = fonts_now();
    const FontFace *best = NULL;
    for (int i = 0; i < l->n; i++) {
        const FontFace *f = &l->v[i];
        if (_stricmp(f->is.family, of)) continue;
        if (!_stricmp(f->is.style, like)) return f;
        if (!best || abs(f->is.weight - 400) + f->is.italic * 1000 < abs(best->is.weight - 400) + best->is.italic * 1000) best = f;
    }
    return best;
}

static bool has(const char *s, const char *part)
{
    size_t n = strlen(part);
    for (; *s; s++) if (!_strnicmp(s, part, n)) return true;
    return !n;
}

static void take(const FontFace *f)
{
    const FontFace *best = font_like(f->is.family, style);
    str_copy(family, sizeof family, f->is.family);
    chosen(best ? best : f);
}

static void ready(void *arg) { (void)arg; ui_dirty_all(); }

static void view(Rect c, void *user)
{
    (void)user;
    const FontList *l = fonts_now();
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    cut_bottom(&c, dp(8));
    if (search_field(ui_id("search", 0), cut_top(&c, dp(BUTTON_H)), search, sizeof search, tr("text.font.search"))) scroll.y = 0;
    cut_top(&c, dp(6));
    /* one row for each family */
    static VEC(const FontFace *) row;
    int now = -1;
    row.n = 0;
    for (int i = 0; i < l->n; i++) {
        if (i && !_stricmp(l->v[i].is.family, l->v[i - 1].is.family)) continue;
        if (!has(l->v[i].is.family, search)) continue;
        if (!_stricmp(l->v[i].is.family, family)) now = row.n;
        vec_push(&row, &l->v[i]);
    }
    int go = ui_key_hit(VK_DOWN) ? 1 : ui_key_hit(VK_UP) ? -1 : 0;
    if (go && row.n) { take(row.v[now = iclamp(now + go, 0, row.n - 1)]); show_it = true; }
    float step = dp(ROW) + dp(1);
    if (show_it && now >= 0 && scroll.height > 0) {
        float y = (float)now * step;
        if (y < scroll.y || y + step > scroll.y + rect_h(c)) scroll.y = fmax2(0, y - rect_h(c) / 2);
        show_it = false;
    }
    if (!row.n) draw_text(c, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(l->n ? "text.font.none" : "text.font.reading"));
    Rect seen = c, b = scroll_begin(ui_id("scroll", 0), seen, &scroll);
    float top = b.y0;
    int first = imax(0, (int)((seen.y0 - top) / step)), last = imin(row.n, (int)((seen.y1 - top) / step) + 1);
    for (int i = first; i < last; i++) {            /* only those in sight, and only those are opened */
        const FontFace *f = font_like(row.v[i]->is.family, "Regular");
        Rect r = rect(b.x0, top + (float)i * step, rect_w(b), dp(ROW));
        Act a = ui_act(ui_id("font", i), rect_and(r, seen));
        bool on = i == now, failed;
        draw_rect(r, dp(3), on ? theme.press : a.hot ? theme.hover : theme.raised);
        if (a.pressed) take(row.v[i]);
        if (a.pressed && a.twice) dialog_close();
        Rect t = { r.x0 + dp(8), r.y0, r.x1 - dp(8), r.y1 };
        if (f->brought) draw_icon(cut_right(&t, dp(18)), "folder", 12, theme.muted);
        float w = draw_text((Rect){ t.x0, t.y0, t.x0 + rect_w(t) * .62f, t.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, on ? theme.accent : theme.text, f->is.family);
        Typeface *face = typeface_ask(f->where, f->face, ready, &failed);
        if (face && font_glyph(typeface_font(face), 'A')) draw_sample((Rect){ t.x0 + w + dp(8), t.y0, t.x1, t.y1 }, typeface_font(face), (u64)str_hash(f->where) << 8 | (u64)f->face, 16, theme.muted, "Ag\xC3\xB1 123");
        typeface_free(face);
    }
    scroll_end(ui_id("scroll", 0), seen, &scroll, (float)row.n * step);
    Answer a = dialog_foot(foot, tr("text.font.done"), true, NULL);
    if (a == DIALOG_YES || a == DIALOG_NO) dialog_close();
}

void font_picker_open(const char *of, const char *like, void (*fn)(const FontFace *))
{
    str_copy(family, sizeof family, of);
    str_copy(style, sizeof style, like);
    chosen = fn;
    search[0] = 0;
    show_it = true;
    dialog_open("text.font", 380, 460, view, NULL);
    dialog_aside();
}
