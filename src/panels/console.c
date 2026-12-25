/* Where programs are written: what was run, what it said, and the next one. */
#include "app/app.h"
#include "app/commands.h"
#include "core/str.h"
#include "dock/dock.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "platform/clipboard.h"
#include "platform/win.h"
#include "script/session.h"
#include "ui/textarea.h"
#include "ui/widgets.h"

typedef enum { ASKED, SAID, WRONG } Kind;
typedef struct { Kind kind; char *s; int lines; } Entry;

static VEC(Entry) past;
static TextArea area;
static bool ready, wanted, bottom = true;
static Scroll scroll;
static int back = -1;                   /* of what was run, which one is there now; -1: a new one */
static char *begun;                     /* and what there was before looking for it */

static void add(Kind kind, const char *s)
{
    Entry e = { kind, mem_strdup(s), 1 };
    size_t n = strlen(e.s);
    while (n && e.s[n - 1] == '\n') e.s[--n] = 0;
    for (const char *p = e.s; *p; p++) e.lines += *p == '\n';
    vec_push(&past, e);
    bottom = true;
    dock_dirty("console");
}

static void done(bool ok, const char *out, const ScriptError *e, void *user)
{
    char why[256], line[320];
    char *text = user;
    if (*out) add(SAID, out);
    if (!ok) {
        session_why(e, why, sizeof why);
        snprintf(line, sizeof line, "%s %d: %s", tr("console.line"), e->line, why);
        add(WRONG, line);
        /* to be put right, unless something else is being written already */
        if (!area.e.n) {
            text_area_set(&area, text);
            int at = 0;
            for (int i = 1; i < e->line && strchr(area.e.s + at, '\n'); i++) at = (int)(strchr(area.e.s + at, '\n') - area.e.s) + 1;
            for (int i = 1; i < e->col && area.e.s[at] && area.e.s[at] != '\n'; i++) at = editing_ahead(&area.e, at, false);
            editing_put(&area.e, at, at);
        }
    }
    mem_free(text);
    ui_dirty_all();
}

static void run(void)
{
    const char *s = area.e.s;
    while (*s == ' ' || *s == '\n') s++;
    if (!*s) return;
    char *text = mem_strdup(area.e.s);
    for (size_t n = strlen(text); n && (text[n - 1] == '\n' || text[n - 1] == ' ');) text[--n] = 0;
    add(ASKED, text);
    text_area_set(&area, "");
    back = -1;
    session_run(text, done, text);
}

/* Another one of those that were run. */
static bool recall(int by)
{
    int i = back < 0 ? past.n : back;
    do i += by; while (i >= 0 && i < past.n && past.v[i].kind != ASKED);
    if (i < 0) return false;
    if (back < 0) { if (by > 0) return false; mem_free(begun); begun = mem_strdup(area.e.s); }
    back = i < past.n ? i : -1;
    text_area_set(&area, back < 0 ? begun : past.v[back].s);
    return true;
}

static void keys(void)
{
    const char *s = area.e.s;
    int at = editing_main(&area.e)->at, lines = text_area_lines(&area), line = text_area_line(&area);
    if (area.e.c.n > 1 && ui_key_hit(VK_ESCAPE)) { editing_alone(&area.e); ui_dirty_all(); }
    if (ui_key_hit(VK_ESCAPE)) { if (session_busy()) session_stop(); else ui_set_focus(0); return; }
    if (!in.shift && !in.ctrl && !editing_some(&area.e)) {
        if (!line && (lines == 1 || back >= 0) && ui_key_hit(VK_UP)) { if (recall(-1)) editing_put(&area.e, 0, 0); return; }
        if (line == lines - 1 && back >= 0 && ui_key_hit(VK_DOWN)) { recall(1); return; }
    }
    if (!ui_key_hit(VK_RETURN)) return;
    in.text[0] = 0;
    int from = at, gap = 0;
    while (from && s[from - 1] != '\n') from--;
    while (s[from + gap] == ' ') gap++;
    bool opens = script_opens(s + from), blank = from + gap == at && !s[at];
    if (in.ctrl || (!in.shift && (lines == 1 ? !opens && !s[at] : blank))) { run(); return; }
    char next[256] = "\n";
    gap = imin(gap, at - from);
    if (opens && at > from + gap) gap += 4;
    memset(next + 1, ' ', (size_t)imin(gap, 250));
    next[1 + imin(gap, 250)] = 0;
    editing_insert(&area.e, next);
    area.look = true;
    ui_dirty_all();
}

static void draw_past(Rect r)
{
    if (bottom) scroll.y = 1e9f;
    if (ui_over(r) && in.wheel > 0) bottom = false;
    Rect c = scroll_begin(ui_id("past", 0), r, &scroll);
    float y = c.y0, step = dp(AREA_LINE);
    if (!past.n) y += draw_paragraph(c, TEXT_BODY, theme.muted, tr("console.hint"), true);
    for (int i = 0; i < past.n; i++) {
        const Entry *e = &past.v[i];
        Rect all = { c.x0, y, c.x1, y + step * (float)e->lines + dp(4) };
        y = all.y1;
        if (all.y1 < r.y0 || all.y0 > r.y1) continue;
        Act a = ui_act(ui_id("entry", i), all);
        if (a.hot) draw_rect(all, dp(3), theme.raised);
        ui_tip(ui_id("entry", i), all, tr(e->kind == ASKED ? "console.again" : "console.copy"));
        if (a.clicked) {
            if (e->kind == ASKED) { text_area_set(&area, e->s); ui_set_focus(ui_id("input", 0)); back = -1; }
            else clipboard_set(e->s);
        }
        if (e->kind == ASKED) draw_icon(rect(all.x0, all.y0 + dp(2), dp(16), step), "chevron-right", 11, theme.accent);
        float ly = all.y0 + dp(2), x = all.x0 + dp(20);
        for (const char *s = e->s;; ly += step) {
            const char *end = strchr(s, '\n');
            size_t n = end ? (size_t)(end - s) : strlen(s);
            if (ly + step > r.y0 && ly < r.y1) {
                if (e->kind == ASKED) draw_code(x, ly, s, n);
                else {
                    char part[1024];
                    str_copy(part, n + 1 < sizeof part ? n + 1 : sizeof part, s);
                    draw_text((Rect){ x, ly, all.x1, ly + step }, ALIGN_LEFT, FONT_MONO, AREA_TEXT, e->kind == WRONG ? theme.danger : theme.muted, part);
                }
            }
            if (!end) break;
            s = end + 1;
        }
    }
    if (y < r.y1 && ui_act(ui_id("blank", 0), (Rect){ r.x0, y, r.x1, r.y1 }).pressed) ui_set_focus(ui_id("input", 0));
    if (scroll.y + rect_h(r) >= scroll.height - 1) bottom = true;
    scroll_end(ui_id("past", 0), r, &scroll, y - c.y0);
}

static void clear(void)
{
    for (int i = 0; i < past.n; i++) mem_free(past.v[i].s);
    vec_free(&past);
    back = -1;
    ui_dirty_all();
}

static void draw(Rect r, void *user)
{
    (void)user;
    if (!ready) { text_area_set(&area, ""); ready = true; }
    u32 id = ui_id("input", 0);
    r = rect_inset(r, dp(8));
    if (wanted) { wanted = false; ui_set_focus(id); }
    if (ui_focus() == id) keys();
    Rect side = cut_right(&r, dp(26));
    cut_right(&r, dp(4));
    if (small_button(ui_id("clear", 0), cut_top(&side, dp(24)), "clear", tr("console.clear"), past.n > 0)) clear();
    if (small_button(ui_id("formulas", 0), cut_top(&side, dp(24)), "formula", tr("panel.formulas"), true)) dock_open("formulas");
    float lines = (float)text_area_lines(&area), h = fmin2(fmax2(lines, 1) * dp(AREA_LINE), rect_h(r) * .65f) + dp(12);
    Rect box = cut_bottom(&r, floorf(h));
    cut_bottom(&r, dp(6));
    Rect go = { side.x0, box.y1 - dp(27), side.x1, box.y1 };
    bool busy = session_busy();
    if (small_button(ui_id("run", 0), go, busy ? "stop" : "play", tr(busy ? "console.stop" : "console.run"), busy || area.e.n)) { if (busy) session_stop(); else run(); }
    draw_past(r);
    draw_rect(box, dp(3), ui_focus() == id ? theme.press : theme.raised);
    text_area(id, (Rect){ box.x0 + dp(8), box.y0 + dp(6), box.x1 - dp(8), box.y1 - dp(6) }, &area, tr("console.write"));
}

/* Whoever opens it is about to write. */
void panel_console_opened(void) { wanted = true; }

void panel_console_register(void)
{
    panel_add(&(Panel){ .id = "console", .title = "panel.console", .icon = "console", .home = HOME_BOTTOM, .size = 250, .draw = draw });
}
