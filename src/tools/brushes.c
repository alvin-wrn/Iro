/* The brush and the eraser: the same tool with settings of its own each. */
#include "app/brush_book.h"
#include "canvas/assist.h"
#include "canvas/snap.h"
#include "canvas/view.h"
#include "core/str.h"
#include "doc/paint.h"
#include "doc/stamp.h"
#include "i18n/lang.h"
#include "tools/color.h"
#include "tools/nib_editor.h"
#include "tools/sway_editor.h"
#include "tools/tool.h"
#include "ui/menu.h"
#include "ui/widgets.h"

static BrushSet sets[2];                /* the brush and the eraser */

static int which(const void *user) { return user == &sets[1]; }

static Brush made(const BrushSet *s)
{
    return (Brush){ .size = (float)s->size * 2, .opacity = (float)s->opacity / 100, .flow = (float)s->flow / 100, .spacing = (float)s->spacing / 100,
                    .by_size = s->by_size, .by_flow = s->by_flow, .nib = s->nib, .sway = brush_sway(s) };
}

/* The magnet also pulls the brush, if that was asked for. */
static void go(const ToolEvent *e)
{
    float x = e->x, y = e->y;
    if (assist.strokes && !e->alt && project_canvas()) snap_point(project_canvas(), view_reach(assist.range), &x, &y);
    paint_pressed(x, y, e->pressure);
}

static void down(const ToolEvent *e, void *user)
{
    Brush b = made(user);
    b.color = color_rgb();
    b.erase = which(user) || e->eraser;
    paint_begin(&b);
    go(e);
}

static void move(const ToolEvent *e, void *user) { (void)user; go(e); }
static void up(const ToolEvent *e, void *user) { (void)e; (void)user; paint_end(); }
static float size(void *user) { return (float)((const BrushSet *)user)->size * 2; }

static void resize(void *user, float to)
{
    ((BrushSet *)user)->size = fclamp(floorf(to + .5f), 1, 2000) / 2;
    ui_dirty_all();
}

/* The edge of what the first touch would paint. */
static int outline(void *user, const float (**to)[4])
{
    static struct { Nib *of; Sway sway[SWAYS]; float at[1000][4]; int n; } seen[2];
    const BrushSet *s = user;
    int k = which(user);
    if (seen[k].of != s->nib || memcmp(seen[k].sway, s->sway, sizeof s->sway)) {
        float m[4], paints;
        nib_ref(s->nib);
        nib_free(seen[k].of);
        seen[k].of = s->nib;
        memcpy(seen[k].sway, s->sway, sizeof s->sway);
        seen[k].n = nib_outline(s->nib, seen[k].at, COUNT(seen[k].at));
        sway_form(s->sway, 0, 1, m, &paints);
        for (int i = 0; i < imin(seen[k].n, COUNT(seen[k].at)); i++) for (int q = 0; q < 4; q += 2) {
            float *p = seen[k].at[i] + q, x = p[0], y = p[1];
            p[0] = m[0] * x + m[1] * y;
            p[1] = m[2] * x + m[3] * y;
        }
    }
    *to = (const float (*)[4])seen[k].at;
    return seen[k].n > COUNT(seen[k].at) ? 0 : seen[k].n;          /* too many: a circle says it better */
}

/* ---- those that are kept ---- */

enum { SAVE = 1000, FORGET = 2000 };
static struct { int id, what; bool ready, naming; } want;
static void pick(void *u) { want.what = (int)(intptr_t)u; want.ready = true; }

static MenuItem item(const char *label, int group, int what)
{
    MenuItem m = { .group = group, .run = pick, .user = (void *)(intptr_t)what };
    str_copy(m.label, sizeof m.label, label);
    return m;
}

static int forgetting(const char *name, MenuItem *out, int cap)
{
    int n = 0;
    (void)name;
    for (; n < book_count() && n < cap; n++) out[n] = item(book_at(n)->name, 0, FORGET + n);
    return n;
}

static void kept(Rect r, BrushSet *s)
{
    int id = which(s);
    bool mine = want.id == id;
    u32 field = ui_id("brush name", id);
    if (mine && want.ready) {
        want.ready = false;
        ui_dirty_all();
        if (want.what == SAVE) {
            char name[64];
            snprintf(name, sizeof name, "%s %d", tr("tool.brush"), book_count() + 1);
            want.naming = true;
            text_field_begin(field, s->name[0] ? s->name : name);
        }
        else if (want.what >= FORGET) book_forget(want.what - FORGET);
        else if (want.what < book_count()) brush_set(s, book_at(want.what));
    }
    if (mine && want.naming) {
        char name[64] = "";
        if (text_field(field, r, name, sizeof name, ALIGN_LEFT) && name[0]) { book_keep(name, s); str_copy(s->name, sizeof s->name, name); }
        if (!text_field_open(field)) { want.naming = false; ui_dirty_all(); }
        return;
    }
    if (small_button(ui_id("brush keep", id), cut_right(&r, dp(ROW_H)), "save", tr("brush.keep"), true)) { want.id = id; pick((void *)(intptr_t)SAVE); ui_dirty_all(); }
    cut_right(&r, dp(2));
    Act a = ui_act(ui_id("brush kept", id), r);
    draw_rect(r, dp(3), a.held ? theme.press : a.hot ? theme.hover : theme.raised);
    Rect t = r;
    draw_icon(cut_right(&t, dp(20)), "chevron", 12, theme.muted);
    t.x0 += dp(7);
    draw_text(t, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, s->name[0] ? s->name : tr("brush.kept"));
    if (!a.pressed) return;
    int n = 0, count = book_count();
    MenuItem *m = mem_alloc((size_t)(count + 2) * sizeof *m);
    for (; n < count; n++) { m[n] = item(book_at(n)->name, 0, n); m[n].checked = !strcmp(book_at(n)->name, s->name); }
    m[n++] = item(tr("brush.keep"), 1, SAVE);
    if (count) { m[n] = item(tr("brush.forget"), 1, 0); str_copy(m[n++].sub, sizeof m[0].sub, "brushes"); }
    want.id = id;
    want.ready = false;
    menu_set_filler(forgetting);
    menu_open(m, n, r);
    mem_free(m);
}

/* A stroke as it would come out, made small if it does not fit. */
static void sample(Rect r, const BrushSet *s)
{
    static struct { BrushSet of; u32 tex, rev, epoch, back; int w, h; Stamp stamp; } seen[2];
    int id = which(s), w = (int)rect_w(r), h = (int)rect_h(r);
    BrushSet *of = &seen[id].of;
    bool same = seen[id].w == w && seen[id].h == h && seen[id].epoch == texture_epoch() && seen[id].back == theme.raised && of->nib == s->nib && of->size == s->size
        && of->flow == s->flow && of->opacity == s->opacity && of->spacing == s->spacing && !memcmp(of->sway, s->sway, sizeof s->sway);
    if (!same && w > 0 && h > 0) {
        float pt[49][2];
        Brush b = made(s);
        Sway sway[SWAYS];
        float k = fmin2(1, (float)h * .3f / ((float)s->size * fmax2(1, sway_most(b.sway)))), m = fmin2((float)h * .5f, (float)w * .2f);
        b.size *= k;
        for (int i = 0; b.sway && i < SWAYS; i++) { sway[i] = s->sway[i]; sway[i].cycle *= k; }
        if (b.sway) b.sway = sway;
        for (int i = 0; i < COUNT(pt); i++) {
            float t = (float)i / (COUNT(pt) - 1);
            pt[i][0] = m + t * ((float)w - 2 * m);
            pt[i][1] = (float)h / 2 - sinf(t * 2 * IRO_PI) * (float)h * .17f;
        }
        u16 *cover = mem_alloc((size_t)w * (size_t)h * sizeof *cover);
        u32 *px = mem_alloc((size_t)w * (size_t)h * sizeof *px);
        stamp_stroke(&seen[id].stamp, &b, (const float (*)[2])pt, COUNT(pt), cover, w, h);
        for (int i = 0; i < w * h; i++) px[i] = color_mix(theme.raised, theme.text, (float)cover[i] / 65535 * b.opacity);
        if (!seen[id].tex) seen[id].tex = texture_new();
        texture_set(seen[id].tex, w, h, 1, px);
        mem_free(cover);
        mem_free(px);
        brush_set(of, s);
        seen[id].rev++;
        seen[id].w = w;
        seen[id].h = h;
        seen[id].epoch = texture_epoch();
        seen[id].back = theme.raised;
    }
    if (seen[id].tex) draw_image(r, (Rect){ 0, 0, 1, 1 }, seen[id].tex, seen[id].rev, false);
}

static float options(Rect r, void *user)
{
    BrushSet *s = user;
    int id = which(s);
    float y = r.y0;
    struct { const char *key; double *v, lo, hi, curve; const char *unit; } rows[] = {
        { "brush.size", &s->size, .5, 1000, 2.5, " px" },
        { "brush.opacity", &s->opacity, 1, 100, 1, " %" },
        { "brush.flow", &s->flow, 1, 100, 1, " %" },
        { "brush.spacing", &s->spacing, 1, 400, 2, " %" },
    };
    kept(cut_top(&r, dp(ROW_H)), s);
    cut_top(&r, dp(ROW_GAP));
    sample(cut_top(&r, dp(56)), s);
    cut_top(&r, dp(ROW_GAP));
    for (int i = 0; i < COUNT(rows); i++) {
        slider(ui_id(rows[i].key, id), cut_top(&r, dp(ROW_H)), tr(rows[i].key), rows[i].v, rows[i].lo, rows[i].hi, rows[i].curve, rows[i].unit);
        cut_top(&r, dp(ROW_GAP));
    }
    cut_top(&r, dp(6));
    nib_editor(&r, id, &s->nib, 0);
    cut_top(&r, dp(6));
    sway_editor(&r, id, s->sway);
    cut_top(&r, dp(2));
    toggle(ui_id("by size", id), cut_top(&r, dp(20)), tr("brush.by.size"), &s->by_size);
    toggle(ui_id("by flow", id), cut_top(&r, dp(20)), tr("brush.by.flow"), &s->by_flow);
    return r.y0 - y;
}

void tool_brush_shape(Nib *n, double reach, const char *name)
{
    int k = !strcmp(tool_current()->id, "eraser");
    nib_editor_put(k, &sets[k].nib, n);
    sets[k].size = fmin(1000, fmax(.5, floor(reach * 10 + .5) / 10));
    str_copy(sets[k].name, sizeof sets[k].name, name);
    tool_choose(k ? "eraser" : "brush");
    ui_dirty_all();
}

void tool_brushes_keep(void) { if (sets[0].nib) book_leave(sets); }

void tool_brushes_register(void)
{
    if (!book_last(sets)) for (int i = 0; i < 2; i++) sets[i] = brush_usual(i == 1);
    tool_add(&(Tool){ .id = "brush", .name = "tool.brush", .icon = "brush", .key = 'B', .cursor = CURSOR_NONE,
                      .down = down, .every = true, .move = move, .up = up, .options = options, .size = size, .resize = resize, .outline = outline, .user = &sets[0] });
    tool_add(&(Tool){ .id = "eraser", .name = "tool.eraser", .icon = "eraser", .key = 'E', .cursor = CURSOR_NONE,
                      .down = down, .every = true, .move = move, .up = up, .options = options, .size = size, .resize = resize, .outline = outline, .user = &sets[1] });
}
