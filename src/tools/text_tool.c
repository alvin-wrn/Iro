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
#include "media/retouch.h"
#include "doc/paint.h"
#include "doc/shape.h"
#include "tools/color.h"
#include "tools/font_picker.h"
#include "tools/text_edit.h"
#include "tools/text_tool.h"
#include "tools/vector.h"
#include "ui/dialog.h"
#include "ui/menu.h"
#include "ui/typing.h"


void notice_say(const char *text, bool bad);

#define KEYBOARD 0x7E87ED17u            /* who has it while text is written */

/* A font on its way: the file of the project, or that of the device. */
typedef struct { char where[520]; int face; } Source;

static Origin set = { .kind = ORIGIN_TEXT, .family = "Segoe UI", .style = "Regular", .size = 64 };     /* for the next one */
static Origin *set_own;                 /* what it holds of others */
static Source set_from;

/* What was sent of a layer that is only chosen, until it is there. */
static struct { Origin *o; u32 layer, ticket; } ahead;

static struct {
    bool on;
    u32 project, canvas, layer, gesture, color;
    bool born, settled;                 /* the layer was seen; and it was the active one */
    Origin o;                           /* without its text, which is in b, nor what is of each letter */
    Origin *own;                        /* what it holds: its other fonts, and its curve */
    u32 ticket;                         /* of the last time it was sent */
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

/* A copy by value, whose curve and other fonts are of `own`. */
static void hold(Origin **own, Origin *to, const Origin *from)
{
    Origin like = *from;
    origin_bare(&like);
    Origin *n = origin_new(&like, NULL);
    origin_free(*own);
    *own = n;
    *to = *n;
}

/* ---- fonts ---- */

static bool in_project(const char *res, int face, Source *out)
{
    const Project *p = project_current();
    for (int i = 0; p && res[0] && i < p->res.n; i++)
        if (!strcmp(p->res.v[i].name, res)) { resource_where(p, &p->res.v[i], out->where, sizeof out->where); out->face = face; return true; }
    return false;
}

/* Where each text that was looked at is. They are as many as texts: what nobody else has goes away. */
typedef struct { Origin *o; Typeset t; } Laid;
static VEC(Laid) known;

static void forget(bool all)
{
    for (int i = known.n - 1; i >= 0; i--) if (all || known.v[i].o->refs == 1) { origin_free(known.v[i].o); typeset_free(&known.v[i].t); vec_remove(&known, i); }
}

static void fonts_came(void) { forget(true); ed.stale = ed.on; ui_dirty_all(); }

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

/* All of them. False: the first is not here, or some are on their way. */
static bool faces_of(const Origin *o, Source *from, bool *lost, Faces *f)
{
    memset(f, 0, sizeof *f);
    Typeface *first = face_of(o, from, lost);
    if (!first) return false;
    bool all = true;
    f->n = 1 + o->spares;
    f->face = mem_alloc((size_t)f->n * sizeof *f->face);
    f->v = mem_alloc((size_t)f->n * sizeof *f->v);
    f->face[0] = first;
    for (int i = 0; i < o->spares; i++) {
        const Spare *s = &o->spare[i];
        Source at = { 0 };
        bool failed = false;
        const FontFace *like = in_project(s->res, s->face, &at) ? NULL : font_like(s->family, s->style);
        if (like && !_stricmp(like->is.style, s->style)) { str_copy(at.where, sizeof at.where, like->where); at.face = like->face; }
        if (at.where[0]) f->face[i + 1] = typeface_ask(at.where, at.face, ready, &failed);
        all = all && (f->face[i + 1] || failed || !at.where[0]);
    }
    for (int i = 0; i < f->n; i++) f->v[i] = f->face[i] ? typeface_font(f->face[i]) : NULL;
    if (!all) letters_leave(f);
    return all;
}

static const Typeset *laid_of(Origin *o)
{
    for (int i = 0; i < known.n; i++) if (known.v[i].o == o) return &known.v[i].t;
    Source from = { 0 };
    bool lost;
    Faces f;
    in_project(o->res, o->face, &from);
    if (!faces_of(o, &from, &lost, &f)) return NULL;
    forget(false);
    Laid n = { .o = origin_ref(o) };
    typeset(f.v, f.n, o, &n.t);
    letters_leave(&f);
    vec_push(&known, n);
    return &known.v[known.n - 1].t;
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
    origin_free(ed.own);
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

static void leave(void *user)
{
    (void)user;
    finish();
    frame_up();
    forget(true);
    origin_free(ahead.o);
    ahead.o = NULL;
}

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
    ed.ticket = paint_ticket();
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
    hold(&ed.own, &ed.o, o);
    ed.stale = true;
    editing_begin(&ed.b, text);
    if (layer && (o->touches || o->forms)) ed.first = origin_new(o, NULL);
    ui_set_focus(KEYBOARD);
}



static bool back(const Origin *o, double x, double y, double *ox, double *oy)
{
    Affine a, b;
    memcpy(a.m, o->m, sizeof a.m);
    return affine_invert(&a, &b) && affine_at(b.m, x, y, ox, oy);
}

static bool inside(const Typeset *t, const Origin *o, double x, double y)
{
    double u, v, m = (t->up + t->down) * .15;
    if (!back(o, x, y, &u, &v)) return false;
    typeset_from(t, u, v, &u, &v);
    return u >= t->box[0] - m && u <= t->box[2] + m && v >= t->box[1] - m && v <= t->box[3] + m;
}

/* The text of the canvas under that point, the highest one. */
static const Layer *text_under(double x, double y, const Typeset **t)
{
    const Canvas *c = project_canvas();
    for (int i = c->layer.n - 1; i >= 0; i--) {
        const Layer *l = &c->layer.v[i];
        if (layer_unseen(l) || layer_still(l) || l->follow || !l->origin || l->origin->kind != ORIGIN_TEXT || (ed.on && l->id == ed.layer)) continue;
        *t = laid_of(l->origin);
        if (*t && inside(*t, l->origin, x, y)) return l;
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
    if (paint_landed(ed.ticket)) {      /* what was changed here goes ahead of it */
        const Origin *now = c->layer.v[k].origin;
        memcpy(ed.o.m, now->m, sizeof ed.o.m);
        if (now != ed.seen && (now->place != ed.o.place || (now->rail && ed.o.rail && !form_same(now->rail, ed.o.rail)))) {        /* somebody else changed its curve */
            Origin *own = origin_railed(&ed.o, now->place, now->rail);
            hold(&ed.own, &ed.o, own);
            origin_free(own);
            ed.stale = true;
        }
    }
    take_letters(c->layer.v[k].origin);
    if (c->active == k) ed.settled = true;
    else if (ed.settled) finish();
}

static void lay(void)
{
    bool lost;
    if (!ed.on || !ed.stale) return;
    Faces f;
    bool here = faces_of(&ed.o, &ed.from, &lost, &f);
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
    if (!here) return;
    typeset_free(&ed.t);
    Origin *o = written();              /* its letters are of ed.first, that stays */
    typeset(f.v, f.n, o, &ed.t);
    origin_free(o);
    letters_leave(&f);
    ed.stale = false;
    ed.laid = true;
}

/* ---- the mouse ---- */

typedef enum { POINT_ONLY, POINT_ALSO, POINT_REACH } Point;       /* one caret there, one more, or the last one goes that far */

static void point(const ToolEvent *e, Point how)
{
    double x, y;
    if (!ed.laid || ed.stale || !back(&ed.o, e->x, e->y, &x, &y)) return;
    typeset_from(&ed.t, x, y, &x, &y);
    int at = typeset_at(&ed.t, x, y);
    if (how == POINT_ALSO) typing_also(&ed.b, at);
    else if (how == POINT_ONLY) typing_press(&ed.b, at, in.clicks);
    else typing_reach(&ed.b, at);
    ui_dirty_all();
}

static void down(const ToolEvent *e, void *user)
{
    (void)user;
    if (!project_canvas()) return;
    check();
    if (frame_down(e)) return;
    if (ed.on && ed.laid && inside(&ed.t, &ed.o, e->x, e->y)) {
        ui_set_focus(KEYBOARD);
        if (e->alt && in.clicks == 2) { editing_word(&ed.b); return; }      /* the one put by the first click */
        point(e, e->alt ? POINT_ALSO : POINT_ONLY);
        ed.holding = true;
        return;
    }
    const Typeset *t;
    const Layer *l = text_under(e->x, e->y, &t);
    if (l) {
        Source from = { 0 };
        begin(l->origin, l->origin->text ? l->origin->text : "", l->id);
        in_project(l->origin->res, l->origin->face, &from);
        ed.from = from;
        if (canvas_layer(project_canvas())->id != l->id) edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = l->id });
        lay();
        point(e, POINT_ONLY);
        ed.holding = true;
        return;
    }
    if (ed.on) { finish(); return; }            /* the first click outside only ends it */
    TextPlace place;
    double along;
    if (frame_drawing(e, &place, &along)) {             /* on that drawing, or in it */
        const Origin *d = vector_layer()->origin;
        Form *rail = form_new(origin_shape(d));
        Origin o = set;
        form_renew(rail);
        o.place = place;
        o.rail = rail;
        o.color = color_rgb();
        memcpy(o.m, d->m, sizeof o.m);
        if (place == TEXT_INSIDE) { o.align = TEXT_CENTER; o.stand = TEXT_MIDDLE; } else if (o.align == TEXT_LEFT) o.slide = along;
        Source from = set_from;
        begin(&o, "", 0);
        form_free(rail);
        ed.from = from;
        str_copy(ed.path, sizeof ed.path, from.where);
        return;
    }
    ed.boxing = true;
    ed.x0 = e->x;
    ed.y0 = e->y;
}

static void move(const ToolEvent *e, void *user) { (void)user; if (!frame_move(e) && ed.holding) point(e, POINT_REACH); }

static void up(const ToolEvent *e, void *user)
{
    (void)user;
    if (frame_up()) return;
    if (ed.holding) editing_tidy(&ed.b);
    ed.holding = false;
    if (!ed.boxing) return;
    ed.boxing = false;
    if (!project_canvas()) return;
    double aspect = project_current()->aspect, w = fabs(e->x - ed.x0) * aspect, h = fabs(e->y - ed.y0), x = ed.x0, y = ed.y0;
    Origin o = set;
    o.color = color_rgb();
    o.wide = 0;
    if (w * view_now.zoom > dp(12)) {           /* a box: lines are cut to fit in it */
        x = fmin(x, e->x);
        y = fmin(y, e->y);
        o.wide = floor(w + .5);
        o.high = floor(fmax(h, 1) + .5);
    }
    const double m[9] = { 1 / aspect, 0, floor(x + .5), 0, 1, floor(y + .5) };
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
        to = line < 0 ? 0 : line >= ed.t.line.n ? b->n : typeset_at(&ed.t, goal + ed.t.box[0], ed.t.line.v[line].y + (ed.t.line.v[line].down - ed.t.line.v[line].up) / 2);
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

static void keys(void)
{
    static const struct { int key; Go way; } ways[] = { { VK_LEFT, GO_LEFT }, { VK_RIGHT, GO_RIGHT }, { VK_UP, GO_UP }, { VK_DOWN, GO_DOWN }, { VK_HOME, GO_HOME }, { VK_END, GO_END } };
    Editing *b = &ed.b;
    for (int i = 0; i < COUNT(ways); i++) while (ui_key_hit(ways[i].key)) {
        static const Go columns[] = { GO_DOWN, GO_UP, GO_LEFT, GO_RIGHT };          /* the same keys go the way they point to */
        Go way = ways[i].way;
        if (i < 4 && ed.o.flow) { way = columns[i]; if (i < 2 && ed.o.rightward) way = way == GO_UP ? GO_DOWN : GO_UP; }
        go(way);
    }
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
    Caret was = *editing_main(b);
    int carets = b->c.n;
    if (typing_edit(b, true)) changed();
    else if (carets != b->c.n || memcmp(&was, editing_main(b), sizeof was)) ui_dirty_all();
    if (in.ctrl && !in.alt) {
        /* the others are for the program, as always */
        while (in.nkeys) { int vk = in.keys[0]; ui_key_hit(vk); command_key(vk, true, in.shift); if (!ed.on) return; }
    }
}
/* ---- what is seen ---- */

static Pt spot(const Origin *o, double x, double y)
{
    double px = -1e6, py = -1e6;
    affine_at(o->m, x, y, &px, &py);
    return (Pt){ view_x(px, py), view_y(px, py) };
}

/* From one place of the flat plane to another in the same line: along a curve, in as many pieces as it takes. */
static void stroke(const Typeset *t, const Origin *o, double x0, double x1, double y, double high, u32 color)
{
    double a = x0, u, v;
    int n = !t->rail ? 1 : iclamp((int)ceil(fabs(x1 - x0) / rail_length(t->rail) * 96), 1, 400);
    typeset_to(t, a, y, &u, &v);
    Pt p = spot(o, u, v);
    for (int i = 1; i <= n; i++) {
        double b = x0 + (x1 - x0) * i / n;
        typeset_to(t, b, y, &u, &v);
        Pt q = spot(o, u, v);
        if (high > 0) {                 /* as wide as the line is high there, and with straight ends, for they are seen through */
            typeset_to(t, (a + b) / 2, y - high / 2, &u, &v);
            Pt h = spot(o, u, v);
            typeset_to(t, (a + b) / 2, y + high / 2, &u, &v);
            Pt d = spot(o, u, v);
            float wide = hypotf(h.x - d.x, h.y - d.y), run = hypotf(q.x - p.x, q.y - p.y), c = run > 0 ? (q.x - p.x) / run : 1, s = run > 0 ? (q.y - p.y) / run : 0;
            draw_turned_rect((Turned){ p.x + s * wide / 2, p.y - c * wide / 2, run, wide, c, s }, color);
        } else draw_line(p.x, p.y, q.x, q.y, dp(1), color);
        p = q;
        a = b;
    }
}

static void under(const Typeset *t, const Origin *o, u32 color)
{
    for (int i = 0; i < t->line.n; i++) {
        const Line *l = &t->line.v[i];
        if (l->width > 0) stroke(t, o, l->x, l->x + l->width, l->y + l->down * .35, 0, color);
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
        if (to == l->to && b > l->to) x1 = fmax(x1, x0) + l->up * .15;       /* the end of the line is chosen too */
        stroke(t, &ed.o, x0, x1, l->y + (l->down - l->up) / 2, l->up + l->down, color_alpha(theme.accent, .35f));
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
    bool framed = !busy && frame_over(e, here && !ed.holding);
    if (here && framed) ui_set_cursor(CURSOR_ARROW);
    else if (here) {
        const Typeset *t;
        TextPlace place;
        double along;
        const Layer *l = in.down[MOUSE_LEFT] ? NULL : text_under(e->x, e->y, &t);
        bool mine = ed.on && ed.laid && inside(&ed.t, &ed.o, e->x, e->y);
        if (l && !mine) under(t, l->origin, theme.accent);
        if (!l && !ed.on && !in.down[MOUSE_LEFT] && frame_drawing(e, &place, &along)) {
            const Origin *d = vector_layer()->origin;
            vector_draw(origin_shape(d), d->round, d->m, theme.accent);
            draw_icon(rect(in.x + dp(12), in.y + dp(10), dp(18), dp(18)), place == TEXT_ALONG ? "text-along" : "text-inside", 16, theme.accent);
        }
        ui_set_cursor(l || mine || ed.holding ? CURSOR_TEXT : CURSOR_CROSS);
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
        double u[2], v[2];
        typeset_to(&ed.t, ed.t.caret[c.at], l->y - l->up, &u[0], &v[0]);
        typeset_to(&ed.t, ed.t.caret[c.at], l->y + l->down, &u[1], &v[1]);
        Pt a = spot(&ed.o, u[0], v[0]), b = spot(&ed.o, u[1], v[1]);
        /* of two tones, to be seen over anything */
        draw_line(a.x + 1, a.y + 1, b.x + 1, b.y + 1, dp(2), 0xA0000000);
        draw_line(a.x, a.y, b.x, b.y, dp(1.5f), 0xFFFFFFFF);
    }
}

/* ---- for the others of the tool ---- */

Origin text_subject(const Layer **layer)
{
    const Canvas *c = project_canvas();
    *layer = NULL;
    if (ed.on) {
        Origin o = ed.o;
        if (ed.first) o.touches = ed.first->touches;    /* only how many there are: they are not at the bytes they say */
        o.touch = NULL;
        return o;
    }
    if (c && canvas_layer(c)->origin && canvas_layer(c)->origin->kind == ORIGIN_TEXT) { *layer = canvas_layer(c); return ahead.o && ahead.layer == (*layer)->id && !paint_landed(ahead.ticket) ? *ahead.o : *(*layer)->origin; }
    return set;
}

bool text_writing(void) { return ed.on; }
void text_fonts(void) { begin_fonts(); }

const Typeset *text_laid(void)
{
    const Layer *l;
    if (ed.on) return ed.laid && !ed.stale ? &ed.t : NULL;
    text_subject(&l);
    return l ? laid_of(ahead.o && ahead.layer == l->id && !paint_landed(ahead.ticket) ? ahead.o : l->origin) : NULL;
}

void text_apply(const Origin *o, const FontFace *font)
{
    const Layer *l;
    text_subject(&l);
    /* the next one is as this; it goes first, as what o holds may be of what is changed after */
    Affine a = affine_near(o->m, 0, 0);
    double k = l || ed.on ? hypot(a.m[1], a.m[4]) : 1;
    Origin next = *o;
    next.res[0] = 0;
    next.wide = next.high = next.slide = next.rise = 0;
    next.place = TEXT_FREE;
    next.rail = NULL;
    next.size = o->size * k;
    hold(&set_own, &set, &next);
    if (font) { str_copy(set_from.where, sizeof set_from.where, font->where); set_from.face = font->face; }
    if (ed.on) {
        hold(&ed.own, &ed.o, o);
        if (font) {
            str_copy(ed.from.where, sizeof ed.from.where, font->where);
            str_copy(ed.path, sizeof ed.path, font->where);
            ed.from.face = font->face;
        }
        changed();
        lay();
    } else if (l) {
        Edit e = { .kind = EDIT_LAYER_ORIGIN, .layer = l->id, .origin = origin_new(o, l->origin->text), .gesture = ui_gesture() };
        if (font) str_copy(e.path, sizeof e.path, font->where);
        origin_free(ahead.o);
        ahead.o = font ? NULL : origin_new(e.origin, NULL);        /* its font has no name in the project yet */
        ahead.layer = l->id;
        edit_do(e);
        ahead.ticket = paint_ticket();
    }
    ui_dirty_all();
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
    tool_add(&(Tool){ .id = "text", .name = "tool.text", .icon = "text", .key = 'T', .cursor = CURSOR_CROSS, .down = down, .move = move, .up = up, .over = over, .leave = leave, .options = text_options });
}
