/* The brush and the eraser: the same tool with settings of its own each. */
#include "app/brush_book.h"
#include "canvas/assist.h"
#include "canvas/follow.h"
#include "canvas/guides.h"
#include "canvas/snap.h"
#include "canvas/view.h"
#include "core/str.h"
#include "doc/paint.h"
#include "doc/stamp.h"
#include "i18n/lang.h"
#include "tools/color.h"
#include "tools/nib_editor.h"
#include "tools/sections.h"
#include "tools/sway_editor.h"
#include "tools/tool.h"
#include "ui/menu.h"
#include "ui/values.h"

static BrushSet sets[2];                /* the brush and the eraser */

static int which(const void *user) { return user == &sets[1]; }

static Brush made(const BrushSet *s)
{
    return (Brush){ .size = (float)s->size * 2, .opacity = (float)s->opacity / 100, .flow = (float)s->flow / 100, .spacing = (float)s->spacing / 100,
                    .by_size = s->by_size, .by_flow = s->by_flow, .nib = s->nib, .sway = brush_sway(s) };
}

/* ---- the way each of them has gone ----

   What changes as it goes does not begin again with each click: from the last touch to the next one it goes on, as if the hand had
   not been lifted. It is so while the canvas and the changes are the same. */

static struct { bool begun; u32 canvas; Sway sway[SWAYS]; double gone; float x, y; } ways[2];
static struct { bool waiting, on; int k; Brush b; } stroke;

static bool goes_on(int k)
{
    const Canvas *c = project_canvas();
    return ways[k].begun && c && ways[k].canvas == c->id && !memcmp(ways[k].sway, sets[k].sway, sizeof sets[k].sway);
}

static double way_at(int k, float x, float y) { return goes_on(k) ? ways[k].gone + hypotf(x - ways[k].x, y - ways[k].y) : 0; }

static void put(float x, float y, float pressure)
{
    int k = stroke.k;
    double gone = way_at(k, x, y);
    if (stroke.waiting) { stroke.b.way = gone; paint_begin(&stroke.b); stroke.waiting = false; stroke.on = true; }
    if (!goes_on(k)) { ways[k].begun = true; ways[k].canvas = project_canvas()->id; memcpy(ways[k].sway, sets[k].sway, sizeof sets[k].sway); }
    ways[k].gone = gone;
    ways[k].x = x;
    ways[k].y = y;
    paint_pressed(x, y, pressure);
}

/* With the magnet, along the guides that are seen; Alt lets go of them. */
static bool guided(bool alt) { return assist.snap && assist.strokes && assist.guides && !alt; }

static void go(const ToolEvent *e)
{
    const Canvas *c = project_canvas();
    if (!c) return;
    follow_to(c, project_current()->aspect, view_reach(assist.range), fmax(.5, view_reach(2)), e->x, e->y, e->pressure, !guided(e->alt), put);
    snap_on(follow_guide());
}

static void down(const ToolEvent *e, void *user)
{
    stroke.b = made(user);
    stroke.b.color = color_rgb();
    stroke.b.erase = which(user) || e->eraser;
    stroke.k = which(user);
    stroke.waiting = true;
    follow_begin();
    go(e);
}

static void move(const ToolEvent *e, void *user) { (void)user; if (stroke.waiting || stroke.on) go(e); }
static void up(const ToolEvent *e, void *user) { (void)e; (void)user; if (stroke.on) paint_end(); stroke.on = stroke.waiting = false; }
/* Where it would begin, before it does. */
static void over(const ToolEvent *e, bool here, void *user)
{
    double x, y;
    (void)user;
    if (here && !in.down[MOUSE_LEFT] && !e->ctrl && guided(e->alt) && follow_near(project_canvas(), project_current()->aspect, view_reach(assist.range), e->x, e->y, &x, &y)) guides_dot(x, y, 3, theme.accent);
}

static float size(void *user) { return (float)((const BrushSet *)user)->size * 2; }

static void resize(void *user, float to)
{
    ((BrushSet *)user)->size = fmin(2 * BRUSH_MOST, fmax(1, floor(to + .5))) / 2;
    ui_dirty_all();
}

/* The edge of what a touch there would paint now. */
static int outline(void *user, const float (**to)[4])
{
    static struct { Nib *of; float at[1000][4]; int n; } seen[2];
    static float now[1000][4];
    const BrushSet *s = user;
    int k = which(user);
    if (seen[k].of != s->nib) {
        nib_ref(s->nib);
        nib_free(seen[k].of);
        seen[k].of = s->nib;
        seen[k].n = nib_outline(s->nib, seen[k].at, COUNT(seen[k].at));
    }
    *to = (const float (*)[4])seen[k].at;
    if (brush_sway(s) && seen[k].n <= COUNT(now)) {
        float m[4], paints;
        sway_form(s->sway, way_at(k, view_back_x(in.x, in.y), view_back_y(in.x, in.y)), 1, m, &paints);
        for (int i = 0; i < seen[k].n; i++) for (int q = 0; q < 4; q += 2) {
            const float *p = seen[k].at[i] + q;
            now[i][q] = m[0] * p[0] + m[1] * p[1];
            now[i][q + 1] = m[2] * p[0] + m[3] * p[1];
        }
        *to = (const float (*)[4])now;
    }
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
    kept(cut_top(&r, dp(ROW_H)), s);
    cut_top(&r, dp(ROW_GAP));
    sample(cut_top(&r, dp(48)), s);

    if (section(&r, "brush.stroke")) {
        Values f = values(&r, 2);
        double wide = s->size * 2;
        if (value_next(&f, ui_id("size", id), tr("brush.size"), &wide, 1, 2 * BRUSH_MOST, true, " px")) s->size = wide / 2;
        value_next(&f, ui_id("spacing", id), tr("brush.spacing"), &s->spacing, 1, 400, false, " %");
        value_next(&f, ui_id("opacity", id), tr("brush.opacity"), &s->opacity, 1, 100, false, " %");
        value_next(&f, ui_id("flow", id), tr("brush.flow"), &s->flow, 1, 100, false, " %");
    }
    if (section(&r, "nib.title")) nib_editor(&r, id, &s->nib);
    if (section(&r, "sway")) sway_editor(&r, id, s->sway);
    if (section(&r, "brush.pen")) {
        toggle(ui_id("by size", id), cut_top(&r, dp(20)), tr("brush.by.size"), &s->by_size);
        toggle(ui_id("by flow", id), cut_top(&r, dp(20)), tr("brush.by.flow"), &s->by_flow);
    }
    section_follow(&r);
    return r.y0 - y;
}
void tool_brush_shape(Nib *n, double reach, const char *name)
{
    int k = !strcmp(tool_current()->id, "eraser");
    nib_editor_put(k, &sets[k].nib, n);
    sets[k].size = fmin(BRUSH_MOST, fmax(.5, floor(reach * 10 + .5) / 10));
    str_copy(sets[k].name, sizeof sets[k].name, name);
    tool_choose(k ? "eraser" : "brush");
    ui_dirty_all();
}

void tool_brushes_keep(void) { if (sets[0].nib) book_leave(sets); }

void tool_brushes_register(void)
{
    if (!book_last(sets)) for (int i = 0; i < 2; i++) sets[i] = brush_usual(i == 1);
    tool_add(&(Tool){ .id = "brush", .name = "tool.brush", .icon = "brush", .key = 'B', .cursor = CURSOR_NONE,
                      .down = down, .every = true, .move = move, .up = up, .options = options, .size = size, .resize = resize, .outline = outline, .over = over, .user = &sets[0] });
    tool_add(&(Tool){ .id = "eraser", .name = "tool.eraser", .icon = "eraser", .key = 'E', .cursor = CURSOR_NONE,
                      .down = down, .every = true, .move = move, .up = up, .options = options, .size = size, .resize = resize, .outline = outline, .over = over, .user = &sets[1] });
}
