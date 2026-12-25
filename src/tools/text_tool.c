/* Writing on the canvas. The text is a layer of its own from the first letter, and
   it can be written in again at any time: what is on the canvas is always what the
   project has. */
#include "app/commands.h"
#include "canvas/view.h"
#include "core/editing.h"
#include "core/str.h"
#include "doc/edit.h"
#include "doc/transform.h"
#include "files/resources.h"
#include "i18n/lang.h"
#include "media/typeset.h"
#include "platform/clipboard.h"
#include "tools/color.h"
#include "tools/font_picker.h"
#include "tools/links.h"
#include "tools/text_tool.h"
#include "tools/tool.h"
#include "ui/dialog.h"
#include "ui/menu.h"
#include "ui/widgets.h"

void notice_say(const char *text, bool bad);

#define KEYBOARD 0x7E87ED17u            /* who has it while text is written */

/* A font on its way: the file of the project, or that of the device. */
typedef struct { char where[520]; int face; } Source;

static Origin set = { .kind = ORIGIN_TEXT, .family = "Segoe UI", .style = "Regular", .size = 64 };     /* for the next one */
static Source set_from;

static struct {
    bool on;
    u32 project, canvas, layer, gesture, color;
    bool born, settled;                 /* the layer was seen; and it was the active one */
    Origin o;                           /* without its text, which is in b, nor what is of each letter */
    Origin *first;                      /* as it was when it began to be written, for its retouches and its own letters; or NULL */
    const Origin *seen;                 /* the last one of the project that was looked at: only to know that it is another */
    int fresh;                          /* the place given to what was written after, when something is of it */
    char path[520];                     /* of the font, when it was chosen here */
    Source from;
    Editing b;
    Typeset t;                          /* where everything is, once the font is read */
    bool laid, stale, holding, boxing;
    double x0, y0;
} ed;

static void ready(void *arg) { (void)arg; ui_dirty_all(); }

/* ---- fonts ---- */

static bool in_project(const char *res, int face, Source *out)
{
    const Project *p = project_current();
    for (int i = 0; p && res[0] && i < p->res.n; i++)
        if (!strcmp(p->res.v[i].name, res)) { resource_where(p, &p->res.v[i], out->where, sizeof out->where); out->face = face; return true; }
    return false;
}

static void fonts_came(void) { ui_dirty_all(); }

static void begin_fonts(void)
{
    fonts_start(fonts_came);
    const Project *p = project_current();
    char where[520];
    for (int i = 0; p && i < p->res.n; i++)
        if (p->res.v[i].kind == RES_FONT && !p->res.v[i].by_itself) { resource_where(p, &p->res.v[i], where, sizeof where); fonts_bring(where); }
    if (!set_from.where[0]) {
        wchar_t w[MAX_PATH];
        GetWindowsDirectoryW(w, MAX_PATH);
        char *s = wide_to_utf8(w);
        snprintf(set_from.where, sizeof set_from.where, "%s\\Fonts\\segoeui.ttf", s);
        mem_free(s);
    }
}

/* The font of a text. NULL while it is read; *lost when there is none. */
static Typeface *face_of(const Origin *o, Source *from, bool *lost)
{
    bool failed = !from->where[0];
    *lost = false;
    Typeface *t = failed ? NULL : typeface_ask(from->where, from->face, ready, &failed);
    if (t || !failed) return t;
    const FontFace *f = font_like(o->family, o->style);
    if (!f || _stricmp(f->is.style, o->style) || !_stricmp(f->where, from->where)) { *lost = fonts_now()->n > 0; return NULL; }
    str_copy(from->where, sizeof from->where, f->where);
    from->face = f->face;
    return typeface_ask(from->where, from->face, ready, &failed);
}

Typeface *text_face(const Origin *o)
{
    Source from = { 0 };
    bool lost;
    begin_fonts();
    in_project(o->res, o->face, &from);
    return face_of(o, &from, &lost);
}

/* ---- the text being written ---- */

static void end(void)
{
    typeset_free(&ed.t);
    editing_end(&ed.b);
    origin_free(ed.first);
    memset(&ed, 0, sizeof ed);
    if (ui_focus() == KEYBOARD) ui_set_focus(0);
    ui_dirty_all();
}

static void finish(void)
{
    if (!ed.on) return;
    bool empty = true;
    for (const char *s = ed.b.s; *s; s++) empty &= *s == ' ' || *s == '\n' || *s == '\t';
    if (empty && ed.layer) edit_do((Edit){ .kind = EDIT_LAYER_DELETE, .canvas = ed.canvas, .layer = ed.layer, .gesture = ed.gesture });
    end();
}

static void leave(void *user) { (void)user; finish(); }

/* As it is now: what was painted, and how each letter looks, goes with its letters, and those that are new come clean. */
static Origin *written(void)
{
    Origin like = ed.o;
    const Origin *f = ed.first;
    if (!f) return origin_new(&like, ed.b.s);
    like.touch = mem_alloc((size_t)(f->touches + 1) * sizeof *like.touch);
    like.pick = mem_alloc((size_t)(f->picks + 1) * sizeof *like.pick);
    for (int i = 0; i < f->touches; i++) for (int k = 0; k < ed.b.n; k++) if (ed.b.who[k] == f->touch[i].at) like.touch[like.touches++] = (Touch){ k, f->touch[i].r };
    for (int i = 0; i < f->picks; i++) for (int k = 0; k < ed.b.n; k++) if (ed.b.who[k] == f->pick[i].at) { like.pick[like.picks++] = (Pick){ k, f->pick[i].form }; break; }
    like.form = f->form;
    like.forms = f->forms;
    Origin *o = origin_new(&like, ed.b.s);
    mem_free(like.touch);
    mem_free(like.pick);
    return o;
}

static void send(void)
{
    if (!ed.layer) {
        if (!ed.b.n) return;
        ed.layer = doc_new_id();
    }
    Edit e = { .kind = EDIT_LAYER_ORIGIN, .canvas = ed.canvas, .layer = ed.layer, .gesture = ed.gesture, .a = 1, .origin = written() };
    str_copy(e.path, sizeof e.path, ed.path);
    edit_do(e);
}

static void changed(void) { ed.stale = true; send(); ui_dirty_all(); }

static void begin(const Origin *o, const char *text, u32 layer)
{
    finish();
    ed.on = true;
    ed.project = project_current()->id;
    ed.canvas = project_canvas()->id;
    ed.layer = layer;
    ed.gesture = 0xC0000000u | doc_new_id();    /* all that is written is undone together */
    ed.color = color_rgb();
    ed.o = *o;
    origin_bare(&ed.o);
    ed.stale = true;
    editing_begin(&ed.b, text);
    if (layer && (o->touches || o->forms)) ed.first = origin_new(o, NULL);
    ui_set_focus(KEYBOARD);
}

static bool back(const Origin *o, double x, double y, double *ox, double *oy)
{
    Affine a, b;
    memcpy(a.m, o->m, sizeof a.m);
    if (!affine_invert(&a, &b)) return false;
    *ox = b.m[0] * x + b.m[1] * y + b.m[2];
    *oy = b.m[3] * x + b.m[4] * y + b.m[5];
    return true;
}

static bool inside(const Typeset *t, const Origin *o, double x, double y)
{
    double u, v, m = (t->up + t->down) * .15;
    return back(o, x, y, &u, &v) && u >= t->box[0] - m && u <= t->box[2] + m && v >= t->box[1] - m && v <= t->box[3] + m;
}

/* The text of the canvas under that point, the highest one. */
static const Layer *text_under(double x, double y, Typeset *t)
{
    const Canvas *c = project_canvas();
    for (int i = c->layer.n - 1; i >= 0; i--) {
        const Layer *l = &c->layer.v[i];
        Source from = { 0 };
        bool lost;
        if (layer_unseen(l) || layer_still(l) || l->follow || !l->origin || l->origin->kind != ORIGIN_TEXT || (ed.on && l->id == ed.layer)) continue;
        in_project(l->origin->res, l->origin->face, &from);
        Typeface *f = face_of(l->origin, &from, &lost);
        if (!f) continue;
        typeset(typeface_font(f), l->origin, t);
        typeface_free(f);
        if (inside(t, l->origin, x, y)) return l;
        typeset_free(t);
    }
    return NULL;
}

/* Somebody else changed how its letters look: the panel, a program, or undoing. */
static void take_letters(const Origin *o)
{
    if (o == ed.seen || strcmp(o->text ? o->text : "", ed.b.s)) return;
    ed.seen = o;
    if (!o->forms && !(ed.first && ed.first->forms)) return;
    if (!ed.fresh) ed.fresh = 1 << 30;
    Origin like = ed.first ? *ed.first : ed.o;
    like.form = o->form;
    like.forms = o->forms;
    like.picks = o->picks;
    like.pick = mem_alloc((size_t)(o->picks + 1) * sizeof *like.pick);
    for (int i = 0; i < o->picks; i++) {
        int *who = &ed.b.who[o->pick[i].at];
        if (*who < 0) *who = ed.fresh++;
        like.pick[i] = (Pick){ *who, o->pick[i].form };
    }
    Origin *now = origin_new(&like, NULL);
    mem_free(like.pick);
    origin_free(ed.first);
    ed.first = now;
    ed.stale = true;
}

/* Still the same project, canvas and layer? They may have been undone or changed. */
static void check(void)
{
    const Canvas *c = project_canvas();
    if (!ed.on) return;
    if (!c || project_current()->id != ed.project) { end(); return; }
    if (c->id != ed.canvas) { finish(); return; }
    int k = ed.layer ? canvas_find_layer(c, ed.layer) : -1;
    if (k < 0) { if (ed.born) end(); return; }
    ed.born = true;
    if (!c->layer.v[k].origin) { end(); return; }
    memcpy(ed.o.m, c->layer.v[k].origin->m, sizeof ed.o.m);
    take_letters(c->layer.v[k].origin);
    if (c->active == k) ed.settled = true;
    else if (ed.settled) finish();
}

static void lay(void)
{
    bool lost;
    if (!ed.on || !ed.stale) return;
    Typeface *f = face_of(&ed.o, &ed.from, &lost);
    if (lost) {                         /* to be written it needs one: that of the next text */
        char s[300];
        snprintf(s, sizeof s, tr("text.font.lost"), ed.o.family);
        notice_say(s, true);
        str_copy(ed.o.family, sizeof ed.o.family, "Segoe UI");
        str_copy(ed.o.style, sizeof ed.o.style, "Regular");
        const FontFace *d = font_like(ed.o.family, ed.o.style);
        if (!d) { end(); return; }
        str_copy(ed.from.where, sizeof ed.from.where, d->where);
        str_copy(ed.path, sizeof ed.path, d->where);
        ed.o.face = ed.from.face = d->face;
        ui_dirty_all();
        return;
    }
    if (!f) return;
    typeset_free(&ed.t);
    Origin *o = written();              /* its letters are of ed.first, that stays */
    typeset(typeface_font(f), o, &ed.t);
    origin_free(o);
    typeface_free(f);
    ed.stale = false;
    ed.laid = true;
}

/* ---- the mouse ---- */

typedef enum { POINT_ONLY, POINT_ALSO, POINT_REACH } Point;       /* one caret there, one more, or the last one goes that far */

static void point(const ToolEvent *e, Point how)
{
    double x, y;
    if (!ed.laid || ed.stale || !back(&ed.o, e->x, e->y, &x, &y)) return;
    int at = typeset_at(&ed.t, x, y);
    if (how == POINT_ALSO) editing_also(&ed.b, at);
    else if (how == POINT_ONLY) editing_put(&ed.b, at, at);
    else { editing_main(&ed.b)->at = at; editing_main(&ed.b)->goal = -1; }
    ui_dirty_all();
}

static void down(const ToolEvent *e, void *user)
{
    (void)user;
    if (!project_canvas()) return;
    check();
    if (ed.on && ed.laid && inside(&ed.t, &ed.o, e->x, e->y)) {
        ui_set_focus(KEYBOARD);
        if (in.clicks == 2) { if (!e->alt) point(e, POINT_ONLY); editing_word(&ed.b); return; }
        point(e, e->alt ? POINT_ALSO : e->shift ? POINT_REACH : POINT_ONLY);
        ed.holding = true;
        return;
    }
    Typeset t = { 0 };
    const Layer *l = text_under(e->x, e->y, &t);
    if (l) {
        Source from = { 0 };
        begin(l->origin, l->origin->text ? l->origin->text : "", l->id);
        in_project(l->origin->res, l->origin->face, &from);
        ed.from = from;
        if (canvas_layer(project_canvas())->id != l->id) edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = l->id });
        ed.t = t;
        ed.laid = true;
        ed.stale = false;
        point(e, POINT_ONLY);
        ed.holding = true;
        return;
    }
    if (ed.on) { finish(); return; }            /* the first click outside only ends it */
    ed.boxing = true;
    ed.x0 = e->x;
    ed.y0 = e->y;
}

static void move(const ToolEvent *e, void *user) { (void)user; if (ed.holding) point(e, POINT_REACH); }

static void up(const ToolEvent *e, void *user)
{
    (void)user;
    if (ed.holding) editing_tidy(&ed.b);
    ed.holding = false;
    if (!ed.boxing) return;
    ed.boxing = false;
    if (!project_canvas()) return;
    double aspect = project_current()->aspect, w = fabs(e->x - ed.x0) * aspect, x = ed.x0, y = ed.y0;
    Origin o = set;
    o.color = color_rgb();
    o.wide = 0;
    if (w * view_now.zoom > dp(12)) {           /* a box: lines are cut to fit in it */
        bool lost;
        Typeface *f = face_of(&o, &set_from, &lost);
        x = fmin(x, e->x);
        y = fmin(y, e->y) + (f ? font_ascent(typeface_font(f)) * o.size / font_units(typeface_font(f)) : o.size);
        typeface_free(f);
        o.wide = floor(w + .5);
    }
    const double m[6] = { 1 / aspect, 0, floor(x + .5), 0, 1, floor(y + .5) };
    memcpy(o.m, m, sizeof o.m);
    Source from = set_from;
    begin(&o, "", 0);
    ed.from = from;
    str_copy(ed.path, sizeof ed.path, from.where);
}

/* ---- the keyboard ---- */

typedef enum { GO_LEFT, GO_RIGHT, GO_UP, GO_DOWN, GO_HOME, GO_END } Go;

static int gone(Caret *c, Go way, bool some)
{
    const Editing *b = &ed.b;
    bool word = in.ctrl, laid = ed.laid && !ed.stale;
    int line = laid ? typeset_line(&ed.t, c->at) : 0;
    const Line *l = laid ? &ed.t.line.v[line] : NULL;
    double goal = -1;
    int to = c->at;
    switch (way) {
    case GO_LEFT: to = some && !in.shift ? caret_from(*c) : editing_back(b, c->at, word); break;
    case GO_RIGHT: to = some && !in.shift ? caret_to(*c) : editing_ahead(b, c->at, word); break;
    case GO_HOME: to = word || !l ? 0 : l->from; break;
    case GO_END: to = word || !l ? b->n : l->to > l->from && line + 1 < ed.t.line.n && l[1].from == l->to ? editing_back(b, l->to, false) : l->to; break;
    case GO_UP: case GO_DOWN:
        if (!l) break;
        goal = c->goal >= 0 ? c->goal : ed.t.caret[c->at] - ed.t.box[0];
        line += way == GO_UP ? -1 : 1;
        to = line < 0 ? 0 : line >= ed.t.line.n ? b->n : typeset_at(&ed.t, goal + ed.t.box[0], ed.t.line.v[line].y);
    }
    c->goal = goal;
    return to;
}

static void go(Go way)
{
    Editing *b = &ed.b;
    if (in.ctrl && in.alt && (way == GO_UP || way == GO_DOWN)) {        /* one more, in the next line */
        Caret c = b->c.v[way == GO_UP ? 0 : b->c.n - 1];
        double goal = c.goal;
        int to = gone(&c, way, false);
        for (int i = 0; i < b->c.n; i++) if (b->c.v[i].at == to) return;
        goal = c.goal;
        editing_also(b, to);
        editing_main(b)->goal = goal;
    } else {
        for (int i = 0; i < b->c.n; i++) {
            Caret *c = &b->c.v[i];
            c->at = gone(c, way, c->at != c->mark);
            if (!in.shift) c->mark = c->at;
        }
        editing_tidy(b);
    }
    ui_dirty_all();
}

static void copy(void)
{
    char *s = editing_chosen(&ed.b);
    if (*s) clipboard_set(s);
    mem_free(s);
}

static void erase(int (*far_)(const Editing *, int, bool))
{
    Editing *b = &ed.b;
    if (!editing_some(b)) {
        for (int i = 0; i < b->c.n; i++) b->c.v[i].mark = far_(b, b->c.v[i].at, in.ctrl);
        editing_tidy(b);
    }
    if (editing_some(b)) { editing_insert(b, ""); changed(); }
}

static void keys(void)
{
    static const struct { int key; Go way; } ways[] = { { VK_LEFT, GO_LEFT }, { VK_RIGHT, GO_RIGHT }, { VK_UP, GO_UP }, { VK_DOWN, GO_DOWN }, { VK_HOME, GO_HOME }, { VK_END, GO_END } };
    Editing *b = &ed.b;
    for (int i = 0; i < COUNT(ways); i++) while (ui_key_hit(ways[i].key)) go(ways[i].way);
    while (ui_key_hit(VK_BACK)) erase(editing_back);
    while (ui_key_hit(VK_DELETE)) erase(editing_ahead);
    if (ui_key_hit(VK_ESCAPE)) {
        if (b->c.n == 1) { finish(); return; }
        editing_alone(b);
        ui_dirty_all();
    }
    if (ui_key_hit(VK_TAB)) { editing_insert(b, "\t"); changed(); }
    while (ui_key_hit(VK_RETURN)) {
        if (in.ctrl) { finish(); return; }
        editing_insert(b, "\n");
        changed();
    }
    if (in.ctrl && !in.alt) {
        if (ui_key_hit('A')) { editing_put(b, b->n, 0); ui_dirty_all(); }
        while (ui_key_hit('D')) { editing_next(b); ui_dirty_all(); }
        if (in.shift && ui_key_hit('L')) { for (int i = 0; i < 1000 && editing_next(b); i++) { } ui_dirty_all(); }
        if (ui_key_hit('C')) copy();
        if (ui_key_hit('X') && editing_some(b)) { copy(); editing_insert(b, ""); changed(); }
        if (ui_key_hit('V')) {
            char *t = clipboard_get();
            if (t && *t) { editing_insert(b, t); changed(); }
            mem_free(t);
        }
        if (ui_key_hit('Z') && (in.shift ? editing_redo(b) : editing_undo(b))) changed();
        if (ui_key_hit('Y') && editing_redo(b)) changed();
        /* the others are for the program, as always */
        while (in.nkeys) { int vk = in.keys[0]; ui_key_hit(vk); command_key(vk, true, in.shift); if (!ed.on) return; }
    } else if (in.text[0]) { editing_insert(b, in.text); changed(); }
    in.text[0] = 0;
}
/* ---- what is seen ---- */

static Pt spot(const Origin *o, double x, double y)
{
    double px = o->m[0] * x + o->m[1] * y + o->m[2], py = o->m[3] * x + o->m[4] * y + o->m[5];
    return (Pt){ view_x(px, py), view_y(px, py) };
}

static void under(const Typeset *t, const Origin *o, u32 color)
{
    for (int i = 0; i < t->line.n; i++) {
        const Line *l = &t->line.v[i];
        double y = l->y + t->down * .35;
        Pt a = spot(o, l->x, y), b = spot(o, l->x + l->width, y);
        if (l->width > 0) draw_line(a.x, a.y, b.x, b.y, dp(1), color);
    }
}

static void selection(Caret c)
{
    int a = caret_from(c), b = caret_to(c);
    const Typeset *t = &ed.t;
    for (int i = 0; a < b && i < t->line.n; i++) {
        const Line *l = &t->line.v[i];
        int from = imax(a, l->from), to = imin(b, l->to);
        if (from > to || (from == to && l->to != l->from)) continue;
        double x0 = t->caret[from], x1 = to == l->to ? l->x + l->width : t->caret[to];
        if (to == l->to && b > l->to) x1 = fmax(x1, x0) + t->up * .15;       /* the end of the line is chosen too */
        double mid = l->y + (t->down - t->up) / 2;
        Pt p = spot(&ed.o, x0, mid), q = spot(&ed.o, x1, mid), h = spot(&ed.o, x0, l->y - t->up), d = spot(&ed.o, x0, l->y + t->down);
        u32 color = color_alpha(theme.accent, .35f);
        if (!ed.o.m[1] && !ed.o.m[3] && !view_now.angle) draw_rect((Rect){ fmin2(p.x, q.x), fmin2(h.y, d.y), fmax2(p.x, q.x), fmax2(h.y, d.y) }, 0, color);
        else draw_line(p.x, p.y, q.x, q.y, hypotf(h.x - d.x, h.y - d.y), color);
    }
}

static void over(const ToolEvent *e, bool here, void *user)
{
    (void)user;
    begin_fonts();
    check();
    bool busy = menu_is_open() || dialog_is_open();
    if (ed.on && !ui_focus() && !busy && !in.down[MOUSE_LEFT]) ui_set_focus(KEYBOARD);      /* back from a field of the panel */
    if (ed.on && ed.color != color_rgb()) { ed.color = ed.o.color = color_rgb(); send(); }
    lay();
    if (ed.on && ui_focus() == KEYBOARD && !busy) { keys(); lay(); }
    if (here) {
        Typeset t = { 0 };
        const Layer *l = in.down[MOUSE_LEFT] ? NULL : text_under(e->x, e->y, &t);
        bool mine = ed.on && ed.laid && inside(&ed.t, &ed.o, e->x, e->y);
        if (l && !mine) under(&t, l->origin, theme.accent);
        ui_set_cursor(l || mine || ed.holding ? CURSOR_TEXT : CURSOR_CROSS);
        typeset_free(&t);
    }
    if (ed.boxing) {
        float x = fmin2((float)ed.x0, e->x), y = fmin2((float)ed.y0, e->y), w = (float)fabs(e->x - ed.x0) * view_now.zoom * view_aspect(), h = (float)fabs(e->y - ed.y0) * view_now.zoom;
        draw_turned_rect((Turned){ view_x(x, y), view_y(x, y), w, h, view_now.c, view_now.s }, color_alpha(theme.accent, .18f));
    }
    if (!ed.on || !ed.laid || ed.stale) return;
    under(&ed.t, &ed.o, theme.accent);
    for (int i = 0; i < ed.b.c.n; i++) {
        Caret c = ed.b.c.v[i];
        selection(c);
        const Line *l = &ed.t.line.v[typeset_line(&ed.t, c.at)];
        Pt a = spot(&ed.o, ed.t.caret[c.at], l->y - ed.t.up), b = spot(&ed.o, ed.t.caret[c.at], l->y + ed.t.down);
        /* of two tones, to be seen over anything */
        draw_line(a.x + 1, a.y, b.x + 1, b.y, dp(2), 0xA0000000);
        draw_line(a.x, a.y, b.x, b.y, dp(1.5f), 0xFFFFFFFF);
    }
}

/* ---- its properties ---- */

/* What they are about: what is written, the text layer in use, or the next one. */
static Origin subject(const Layer **layer)
{
    const Canvas *c = project_canvas();
    *layer = NULL;
    if (ed.on) return ed.o;
    if (c && canvas_layer(c)->origin && canvas_layer(c)->origin->kind == ORIGIN_TEXT) { *layer = canvas_layer(c); return *(*layer)->origin; }
    return set;
}

static void apply(const Origin *o, const FontFace *font)
{
    const Layer *l;
    subject(&l);
    if (ed.on) {
        ed.o = *o;
        origin_bare(&ed.o);
        if (font) {
            str_copy(ed.from.where, sizeof ed.from.where, font->where);
            str_copy(ed.path, sizeof ed.path, font->where);
            ed.from.face = font->face;
        }
        changed();
    } else if (l) {
        Edit e = { .kind = EDIT_LAYER_ORIGIN, .layer = l->id, .origin = origin_new(o, l->origin->text), .gesture = ui_gesture() };
        if (font) str_copy(e.path, sizeof e.path, font->where);
        edit_do(e);
    }
    double wide = set.wide, k = l || ed.on ? hypot(o->m[1], o->m[4]) : 1;
    set = *o;
    origin_bare(&set);
    set.res[0] = 0;
    set.wide = wide;
    set.size = o->size * k;
    if (font) { str_copy(set_from.where, sizeof set_from.where, font->where); set_from.face = font->face; }
    ui_dirty_all();
}

static void font_chosen(const FontFace *f)
{
    const Layer *l;
    Origin o = subject(&l);
    str_copy(o.family, sizeof o.family, f->is.family);
    str_copy(o.style, sizeof o.style, f->is.style);
    o.face = f->face;
    if (l ? o.touches : ed.first && ed.first->touches) notice_say(tr("text.touches.font"), false);
    apply(&o, f);
}

static float options(Rect r, void *user)
{
    (void)user;
    const Layer *l;
    const Project *p = project_current();
    float y = r.y0;
    begin_fonts();
    Origin o = subject(&l);
    double k = l || ed.on ? hypot(o.m[1], o.m[4]) : 1, pt = p && p->unit != UNIT_PX ? p->dpi / 72 : 1;     /* as it is seen, after being scaled */
    Rect row = cut_top(&r, dp(ROW_H));
    Act a = ui_act(ui_id("font", 0), row);
    draw_rect(row, dp(3), a.held ? theme.press : a.hot ? theme.hover : theme.raised);
    draw_icon(cut_right(&row, dp(20)), "chevron", 12, theme.muted);
    row.x0 += dp(7);
    draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, o.family);
    if (a.clicked) font_picker_open(o.family, o.style, font_chosen);
    cut_top(&r, dp(ROW_GAP));
    /* the styles of that family */
    const FontList *all = fonts_now();
    const char *names[64];
    const FontFace *face[64];
    int n = 0, now = -1;
    for (int i = 0; i < all->n && n < COUNT(names); i++) {
        if (_stricmp(all->v[i].is.family, o.family)) continue;
        if (!_stricmp(all->v[i].is.style, o.style)) now = n;
        face[n] = &all->v[i];
        names[n++] = all->v[i].is.style;
    }
    if (dropdown(ui_id("style", 0), cut_top(&r, dp(ROW_H)), names, n, NULL, &now)) font_chosen(face[now]);
    cut_top(&r, dp(ROW_GAP));
    double v = o.size * k / pt;
    if (number_field(ui_id("size", 0), labelled(&r, tr("text.size"), 90), &v, .5, 5000, 2, pt != 1 || (p && p->unit != UNIT_PX) ? "pt" : "px")) { o.size = v * pt / k; apply(&o, NULL); }
    cut_top(&r, dp(ROW_GAP));
    v = o.leading * 100;
    Rect f = labelled(&r, tr("text.leading"), 90), automatic = cut_right(&f, dp(ROW_H));
    cut_right(&f, dp(4));
    if (icon_button(ui_id("auto", 0), automatic, "leading", tr("text.leading.auto"), !o.leading)) { o.leading = o.leading ? 0 : 1.2; apply(&o, NULL); }
    if (o.leading) { if (number_field(ui_id("leading", 0), f, &v, 10, 1000, 1, "%")) { o.leading = v / 100; apply(&o, NULL); } }
    else draw_text((Rect){ f.x0 + dp(7), f.y0, f.x1, f.y1 }, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.muted, tr("text.leading.auto"));
    cut_top(&r, dp(ROW_GAP));
    v = o.tracking;
    if (number_field(ui_id("tracking", 0), labelled(&r, tr("text.tracking"), 90), &v, -500, 5000, 0, "")) { o.tracking = v; apply(&o, NULL); }
    cut_top(&r, dp(ROW_GAP));
    if (l || ed.on) {
        v = o.wide;
        if (number_field(ui_id("wide", 0), labelled(&r, tr("text.wide"), 90), &v, 0, 100000, 0, "px")) { o.wide = v; apply(&o, NULL); }
        cut_top(&r, dp(ROW_GAP));
    }
    static const char *const icons[TEXT_ALIGNS] = { "align-left", "align-center", "align-right" }, *const tips[TEXT_ALIGNS] = { "text.left", "text.center", "text.right" };
    Rect side = cut_top(&r, dp(BUTTON_H));
    for (int i = 0; i < TEXT_ALIGNS; i++) {
        if (icon_button(ui_id("align", i), cut_left(&side, dp(BUTTON_H + 4)), icons[i], tr(tips[i]), (int)o.align == i) && (int)o.align != i) { o.align = (TextAlign)i; apply(&o, NULL); }
        cut_left(&side, dp(2));
    }
    if (l && button(ui_id("color", 0), cut_right(&side, fmin2(rect_w(side), button_width(tr("text.color")))), tr("text.color"), BUTTON_PLAIN, (l->origin->color | 0xFF000000u) != color_rgb())) { o.color = color_rgb(); apply(&o, NULL); }
    cut_top(&r, dp(8));
    cut_top(&r, draw_paragraph(r, TEXT_SMALL, theme.muted, tr(ed.on ? "tool.text.hint.writing" : "tool.text.hint"), true));
    if (l || (ed.on && ed.layer)) {
        cut_top(&r, dp(6));
        if (button(ui_id("letters", 0), cut_top(&r, dp(BUTTON_H)), tr("letters.open"), BUTTON_PLAIN, true)) command_run("layer.letters");
    }
    link_text(&r);
    return r.y0 - y;
}

bool text_is_open(void) { return ed.on; }

u32 text_chosen(int *from, int *to)
{
    if (!ed.on || !ed.layer) return 0;
    *from = caret_from(*editing_main(&ed.b));
    *to = caret_to(*editing_main(&ed.b));
    return ed.layer;
}

void tool_text_register(void)
{
    tool_add(&(Tool){ .id = "text", .name = "tool.text", .icon = "text", .key = 'T', .cursor = CURSOR_CROSS, .down = down, .move = move, .up = up, .over = over, .leave = leave, .options = options });
}
