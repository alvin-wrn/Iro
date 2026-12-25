#include "ui/textarea.h"
#include "core/str.h"
#include "platform/win.h"
#include "ui/typing.h"

void text_area_set(TextArea *t, const char *s)
{
    editing_begin(&t->e, s);
    t->x = t->y = 0;
    t->drag = false;
    t->look = true;
}

int text_area_lines(const TextArea *t)
{
    int n = 1;
    for (const char *s = t->e.s; *s; s++) n += *s == '\n';
    return n;
}

static int start_of(const char *s, int at) { while (at && s[at - 1] != '\n') at--; return at; }
static int end_of(const char *s, int at) { while (s[at] && s[at] != '\n') at++; return at; }

int text_area_line(const TextArea *t)
{
    int n = 0;
    for (int i = 0; i < editing_main(&t->e)->at; i++) n += t->e.s[i] == '\n';
    return n;
}

/* ---- as what each word is ---- */

static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (u8)c >= 0x80; }
static bool digit(char c) { return c >= '0' && c <= '9'; }

static size_t word(const char *s, size_t n, u32 *color)
{
    static const char *const keys[] = { "each", "in", "by", "if", "else", "and", "or", "not", "true", "false", "none" };
    size_t k = 1;
    *color = theme.text;
    if (n > 1 && s[0] == '/' && s[1] == '/') { *color = theme.muted; return n; }
    if (*s == '"' || *s == '\'' || *s == '`') {
        while (k < n && s[k] != *s) k += s[k] == '\\' && k + 1 < n ? 2 : 1;
        *color = color_mix(theme.accent, theme.text, .25f);
        return k < n ? k + 1 : n;
    }
    if (digit(*s) || (*s == '.' && n > 1 && digit(s[1])) || (*s == '#' && n > 1)) {
        while (k < n && (digit(s[k]) || letter(s[k]) || (s[k] == '.' && k + 1 < n && digit(s[k + 1])))) k++;
        *color = theme.accent;
        return k;
    }
    if (letter(*s)) {
        while (k < n && (letter(s[k]) || digit(s[k]))) k++;
        for (int i = 0; i < COUNT(keys); i++) if (strlen(keys[i]) == k && !memcmp(keys[i], s, k)) *color = theme.accent;
        return k;
    }
    *color = color_mix(theme.muted, theme.text, .4f);
    while (k < n && !letter(s[k]) && !digit(s[k]) && !strchr("\"'`#./", s[k])) k++;
    return k;
}

float draw_code(float x, float y, const char *s, size_t n)
{
    float px = AREA_TEXT * ui_scale(), from = x;
    char piece[256];
    while (n) {
        u32 color;
        size_t k = word(s, n, &color);
        for (size_t left = k; left;) {              /* a long one goes in pieces, never through a letter */
            size_t q = left < sizeof piece ? left : sizeof piece - 1;
            while (q < left && q > 1 && ((u8)s[q] & 0xC0) == 0x80) q--;
            memcpy(piece, s, q);
            piece[q] = 0;
            float w = text_width(FONT_MONO, px, piece);
            draw_text((Rect){ x, y, x + w + 2, y + dp(AREA_LINE) }, ALIGN_LEFT, FONT_MONO, AREA_TEXT, color, piece);
            x += w;
            s += q;
            left -= q;
        }
        n -= k;
    }
    return x - from;
}

/* ---- writing ---- */

static float width_to(const char *s, int from, int to) { return text_width_n(FONT_MONO, AREA_TEXT * ui_scale(), s + from, (size_t)(to - from)); }

static int at_x(const char *s, int from, int to, float x)
{
    int i = from;
    while (i < to) {
        int k = i + 1;
        while (k < to && ((u8)s[k] & 0xC0) == 0x80) k++;
        if ((width_to(s, from, i) + width_to(s, from, k)) / 2 > x) break;
        i = k;
    }
    return i;
}

static void go(Caret *c, int to, double goal) { *c = (Caret){ to, in.shift ? c->mark : to, goal }; }

static void up_down(TextArea *t, int lines)
{
    const char *s = t->e.s;
    for (int i = 0; i < t->e.c.n; i++) {
        Caret *c = &t->e.c.v[i];
        int by = lines, at = start_of(s, c->at), to = -1;
        double goal = c->goal >= 0 ? c->goal : width_to(s, at, c->at);
        for (; by < 0 && to < 0; by++) if (at) at = start_of(s, at - 1); else to = 0;
        for (; by > 0 && to < 0; by--) { int e = end_of(s, at); if (s[e]) at = e + 1; else to = e; }
        go(c, to >= 0 ? to : at_x(s, at, end_of(s, at), (float)goal), goal);
    }
    editing_tidy(&t->e);
}

/* To the edges of the line, or with Ctrl of the whole. */
static void edge(TextArea *t, bool end)
{
    const char *s = t->e.s;
    for (int i = 0; i < t->e.c.n; i++) {
        Caret *c = &t->e.c.v[i];
        int from = start_of(s, c->at), k = from;
        while (s[k] == ' ') k++;            /* first where the line begins to say something */
        go(c, end ? in.ctrl ? t->e.n : end_of(s, c->at) : in.ctrl ? 0 : c->at == k ? from : k, -1);
    }
    editing_tidy(&t->e);
}

/* Among the blanks a line begins with, a whole step. */
static void step_back(TextArea *t)
{
    Editing *e = &t->e;
    if (in.ctrl || editing_some(e)) return;
    for (int i = 0; i < e->c.n; i++) {
        int at = e->c.v[i].at, from = start_of(e->s, at), k = from;
        while (k < at && e->s[k] == ' ') k++;
        if (k == at && at > from) e->c.v[i].mark = at - ((at - from - 1) % 4 + 1);
    }
    for (int i = 0; editing_some(e) && i < e->c.n; i++) if (e->c.v[i].at == e->c.v[i].mark) e->c.v[i].mark = editing_back(e, e->c.v[i].at, false);
    editing_tidy(e);
}
/* The lines that are chosen, a step more to the right or to the left. */
static void indent(TextArea *t, bool out)
{
    Caret c = *editing_main(&t->e);
    if (!out && !editing_some(&t->e)) { editing_insert(&t->e, "    "); return; }
    int from = start_of(t->e.s, caret_from(c)), to = end_of(t->e.s, caret_to(c));
    StrBuf o = { 0 };
    bool first = true;
    for (int i = from; i < to || first;) {
        int e = end_of(t->e.s, i);
        first = false;
        if (out) for (int k = 0; k < 4 && t->e.s[i] == ' '; k++) i++;
        else sb_puts(&o, "    ");
        sb_add(&o, t->e.s + i, (size_t)(e - i));
        if (e < to) sb_puts(&o, "\n");
        i = e + 1;
    }
    editing_put(&t->e, to, from);
    editing_insert(&t->e, o.n ? o.s : "");
    editing_put(&t->e, from + (int)o.n, from);
    sb_free(&o);
}

static void keys(TextArea *t, float room)
{
    Editing *e = &t->e;
    int at = editing_main(e)->at, had = e->n;
    int page = imax(1, (int)(room / dp(AREA_LINE)) - 1);
    typing_sides(e);
    while (ui_key_hit(VK_UP)) up_down(t, -1);
    while (ui_key_hit(VK_DOWN)) up_down(t, 1);
    if (ui_key_hit(VK_PRIOR)) up_down(t, -page);
    if (ui_key_hit(VK_NEXT)) up_down(t, page);
    if (ui_key_hit(VK_HOME)) edge(t, false);
    if (ui_key_hit(VK_END)) edge(t, true);
    if (ui_key_hit(VK_TAB)) indent(t, in.shift);
    for (int i = 0; i < in.nkeys; i++) if (in.keys[i] == VK_BACK) { step_back(t); break; }
    typing_edit(e, true);
    if (editing_main(e)->at != at || e->n != had) t->look = true;
}

bool text_area(u32 id, Rect r, TextArea *t, const char *hint)
{
    Act a = ui_act(id, r);
    bool mine = ui_focus() == id;
    float step = dp(AREA_LINE);
    char *was = mem_strdup(t->e.s);
    if (a.hot) ui_set_cursor(CURSOR_TEXT);
    if (a.pressed) { ui_set_focus(id); mine = true; t->drag = true; }
    if (!in.down[MOUSE_LEFT] && t->drag) { t->drag = false; editing_tidy(&t->e); }
    if (mine) keys(t, rect_h(r));
    if (ui_over(r) && in.wheel != 0) { t->y -= in.wheel * step * 3; t->look = false; }
    const char *s = t->e.s;
    if (a.held && t->drag) {
        int at = 0, line = imax(0, (int)floorf((in.y - r.y0 + t->y) / step));
        while (line-- > 0 && s[end_of(s, at)]) at = end_of(s, at) + 1;
        at = at_x(s, at, end_of(s, at), in.x - r.x0 + t->x);
        if (!a.pressed) typing_reach(&t->e, at);
        else if (in.alt) typing_also(&t->e, at);
        else typing_press(&t->e, at, in.clicks);
        t->look = !a.pressed;
    }
    Caret c = *editing_main(&t->e);
    float room = rect_h(r), all = step * (float)text_area_lines(t), cx = width_to(s, start_of(s, c.at), c.at), cy = step * (float)text_area_line(t);
    if (t->look) {
        t->y = fclamp(t->y, cy + step - room, cy);
        t->x = fclamp(t->x, cx - rect_w(r) + dp(8), fmax2(0, cx - dp(8)));
        t->look = false;
    }
    t->y = floorf(fclamp(t->y, 0, fmax2(0, all - room)));
    t->x = floorf(fmax2(0, t->x));
    clip_push(r);
    if (!*s && hint) draw_text((Rect){ r.x0, r.y0, r.x1, r.y0 + step }, ALIGN_LEFT, FONT_MONO, AREA_TEXT, theme.muted, hint);
    float y = r.y0 - t->y, x = r.x0 - t->x;
    for (int i = 0;; y += step) {
        int e = end_of(s, i);
        if (y + step > r.y0 && y < r.y1) {
            for (int k = 0; k < t->e.c.n; k++) {
                int from = caret_from(t->e.c.v[k]), to = caret_to(t->e.c.v[k]);
                if (from == to || from > e || to <= i) continue;
                float x0 = x + width_to(s, i, imax(i, from)), x1 = x + width_to(s, i, imin(e, to)) + (to > e ? dp(4) : 0);
                draw_rect((Rect){ x0, y, x1, y + step }, 0, color_alpha(theme.accent, mine ? .3f : .15f));
            }
            draw_code(x, y, s + i, (size_t)(e - i));
        }
        if (!s[e]) break;
        i = e + 1;
    }
    for (int k = 0; mine && k < t->e.c.n; k++) {
        int at = t->e.c.v[k].at, from = start_of(s, at);
        float down = 0;
        for (int i = 0; i < from; i++) down += s[i] == '\n' ? step : 0;
        draw_rect(rect(floorf(x + width_to(s, from, at)), r.y0 - t->y + down + dp(2), fmax2(1, dp(1.5f)), step - dp(4)), 0, theme.accent);
    }
    clip_pop();
    bool changed = strcmp(was, t->e.s) != 0;
    mem_free(was);
    if (changed) ui_dirty_all();
    return changed;
}
