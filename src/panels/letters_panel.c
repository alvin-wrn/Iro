#include "panels/letters_panel.h"
#include "app/app.h"
#include "app/commands.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "panels/form_view.h"
#include "panels/panel.h"
#include "platform/clock.h"
#include "script/session.h"
#include "tools/text_tool.h"
#include "tools/tool.h"
#include "ui/dialog.h"
#include "ui/menu.h"
#include "ui/widgets.h"

#define CELL 26.f
#define LINES 4                         /* of letters that are seen at once */

static Scroll scroll, list_scroll;
static Rect list_was, plane_was;
static bool seen;

/* What is chosen: letters of the text, all of them the same one, and nodes of its drawing. */
static struct { u32 layer, cp; VEC(int) at; int last; } on;
static VEC(u32) nodes;
static int caret_from_, caret_to_;
static u32 said;                        /* what the text said the last time */

/* The plane: how much larger than when all of it fits, and how far its middle went, in sizes. */
static struct { double zoom, x, y; bool panning; float mx, my; } look = { 1, 0, 0, false, 0, 0 };

typedef enum { NOTHING, NODES, PULL, ADVANCE, BOX } What;
static struct {
    What what;
    int part;
    u32 node, layer;
    bool moved;
    double x, y;                        /* where it was taken, in sizes */
    Form *from;                         /* as it was then */
} held;
static Form *draft;                     /* as it is left, until the project says the same */
static double draft_since;

/* ---- the letters ---- */

static u32 cp_at(const char *text, int at) { const char *s = text + at; return utf8_next(&s); }
static bool blank(u32 cp) { return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r'; }
static int place_of(int at) { for (int i = 0; i < on.at.n; i++) if (on.at.v[i] == at) return i; return -1; }

static void let_go(void)
{
    form_free(draft);
    draft = NULL;
    if (held.what) { form_free(held.from); memset(&held, 0, sizeof held); }
    nodes.n = 0;
}

static void choose_one(const char *text, int at)
{
    u32 cp = cp_at(text, at);
    on.at.n = 0;
    vec_push(&on.at, at);
    on.last = at;
    if (cp != on.cp) look.zoom = 1, look.x = look.y = 0;
    on.cp = cp;
}

/* All the same ones as the first, from one byte to the other. */
static void choose_from(const char *text, int from, int to)
{
    bool any = false;
    for (const char *s = text + from; *s && s < text + to;) {
        int at = (int)(s - text);
        u32 cp = utf8_next(&s);
        if (blank(cp) || (any && cp != on.cp)) continue;
        if (!any) choose_one(text, at); else vec_push(&on.at, at);
        any = true;
    }
}

/* What was chosen may not be there any more. */
static void tidy(const Layer *l, const char *text)
{
    int n = (int)strlen(text), from, to;
    u32 says = str_hash(text);
    if (on.layer != l->id) { let_go(); on.layer = l->id; on.at.n = 0; on.cp = 0; caret_from_ = caret_to_ = -1; }
    if (says != said) { said = says; caret_from_ = caret_to_ = -1; }
    for (int i = on.at.n - 1; i >= 0; i--) {
        int at = on.at.v[i];
        if (at >= n || ((u8)text[at] & 0xC0) == 0x80 || cp_at(text, at) != on.cp) vec_remove(&on.at, i);
    }
    if (text_chosen(&from, &to) == l->id && (from != caret_from_ || to != caret_to_) && to <= n) {      /* the caret of the canvas goes first */
        caret_from_ = from;
        caret_to_ = to;
        if (from < to) choose_from(text, from, to);
        else {                          /* the one after it, or the one before */
            int at = from;
            if (at == n || blank(cp_at(text, at))) { if (at > 0) at--; while (at > 0 && ((u8)text[at] & 0xC0) == 0x80) at--; }
            if (at < n && !blank(cp_at(text, at))) choose_one(text, at);
        }
    }
    if (on.at.n) return;
    for (const char *s = text; *s;) {
        int at = (int)(s - text);
        if (!blank(utf8_next(&s))) { choose_one(text, at); return; }
    }
    on.cp = 0;
}

static void change(const Layer *l, Edit e) { e.layer = l->id; edit_do(e); }

static Edit with_chosen(EditKind kind)
{
    Edit e = { .kind = kind, .a = (int)on.cp, .ids = mem_alloc((size_t)(on.at.n + 1) * sizeof *e.ids), .nids = on.at.n };
    for (int i = 0; i < on.at.n; i++) e.ids[i] = (u32)on.at.v[i];
    return e;
}

/* One cell for each letter, as it looks in the text: those drawn by hand in the accent colour. */
static void cells(Rect r, const Origin *o, const char *text, const Typeface *face)
{
    float side = dp(CELL);
    Rect c = scroll_begin(ui_id("list", 0), r, &list_scroll);
    int across = imax(1, (int)(rect_w(c) / side)), col = 0, row = 0;
    const Font *font = face ? typeface_font(face) : NULL;
    float px = 17;
    for (const char *s = text; *s;) {
        int at = (int)(s - text);
        u32 cp = utf8_next(&s);
        if (cp == '\n') { if (col) row++; col = 0; continue; }
        if (blank(cp)) { if (col) col++; if (col >= across) { col = 0; row++; } continue; }
        Rect b = rect(c.x0 + (float)col * side, c.y0 + (float)row * side, side, side);
        if (++col >= across) { col = 0; row++; }
        if (b.y1 < r.y0 || b.y0 > r.y1) continue;
        char one[8];
        one[utf8_put(one, cp)] = 0;
        bool chosen = place_of(at) >= 0;
        Act a = ui_act(ui_id("letter", at), b);
        if (a.pressed) {
            if (in.ctrl && cp == on.cp && chosen && on.at.n > 1) vec_remove(&on.at, place_of(at));
            else if (in.ctrl && cp == on.cp && !chosen) { vec_push(&on.at, at); on.last = at; }
            else if (in.shift && on.at.n) { int x = imin(at, on.last), y = imax(at, on.last); u32 cp_ = on.cp; VEC(int) more = { 0 };
                for (const char *q = text + x; *q && q <= text + y;) { int k = (int)(q - text); if (utf8_next(&q) == cp_) vec_push(&more, k); }
                if (more.n) { on.at.n = 0; for (int k = 0; k < more.n; k++) vec_push(&on.at, more.v[k]); }
                vec_free(&more);
            } else {
                if (cp != on.cp) let_go();
                choose_one(text, at);
                if (a.twice) for (const char *q = text; *q;) { int k = (int)(q - text); if (utf8_next(&q) == cp && k != at) vec_push(&on.at, k); }
                nodes.n = 0;
            }
            ui_dirty_all();
        }
        if (chosen || a.hot) draw_rect(rect_inset(b, dp(1)), dp(3), chosen ? color_mix(theme.surface, theme.accent, .3f) : theme.hover);
        const Form *f = origin_form(o, at, cp);
        float size = px * ui_scale(), base = floorf((b.y0 + b.y1) / 2 + size * .35f + .5f);
        if (f) {
            if (f->nodes) form_draw(b, f, (b.x0 + b.x1 - (float)f->advance * size) / 2, base, size, theme.accent);
            else draw_rect(rect(b.x0 + side / 2 - dp(4), b.y1 - dp(5), dp(8), dp(2)), 0, theme.accent);
        } else if (font && font_glyph(font, cp)) {
            const AtlasItem *i = text_sample(font, (u64)str_hash(o->family) << 32 | str_hash(o->style), size, one);
            draw_sample((Rect){ b.x0, b.y0, floorf((b.x0 + b.x1 + (float)i->w) / 2 + .5f), b.y1 }, font, (u64)str_hash(o->family) << 32 | str_hash(o->style), px, theme.text, one);
        } else draw_text(b, ALIGN_CENTER, FONT_REGULAR, TEXT_BODY, theme.text, one);
    }
    scroll_end(ui_id("list", 0), r, &list_scroll, (float)(row + (col > 0)) * side);
}

static int cell_rows(Rect r, const char *text)
{
    int across = imax(1, (int)((rect_w(r) - dp(7)) / dp(CELL))), col = 0, row = 0;
    for (const char *s = text; *s && row < LINES;) {
        u32 cp = utf8_next(&s);
        if (cp == '\n') { if (col) row++; col = 0; } else if ((!blank(cp) || col) && ++col >= across) { col = 0; row++; }
    }
    return iclamp(row + (col > 0), 1, LINES);
}

/* ---- which one ---- */

typedef struct { VEC(const char *) name; VEC(u32) id; } Ways;

static void ways_of(const Origin *o, Ways *w)
{
    vec_push(&w->name, tr("letters.font"));
    vec_push(&w->id, 0);
    for (int i = 0; i < o->forms; i++) if (o->form[i].f->cp == on.cp) { vec_push(&w->name, o->form[i].f->name); vec_push(&w->id, o->form[i].f->id); }
}
static int among(const Ways *w, u32 id) { for (int i = 0; i < w->id.n; i++) if (w->id.v[i] == id) return i; return 0; }

static const Form *choosing(Rect *c, const Layer *l)
{
    const Origin *o = l->origin;
    Ways w = { 0 };
    char s[128], one[8];
    one[utf8_put(one, on.cp)] = 0;
    ways_of(o, &w);
    const Form *f = origin_form(o, on.at.v[on.at.n - 1], on.cp);
    int now = among(&w, f ? f->id : 0);
    bool mixed = false;
    for (int i = 0; i < on.at.n; i++) mixed |= origin_form(o, on.at.v[i], on.cp) != f;
    if (mixed) now = -1;
    if (on.at.n > 1) snprintf(s, sizeof s, tr("letters.these"), on.at.n); else str_copy(s, sizeof s, tr("letters.this"));
    if (dropdown(ui_id("this", 0), labelled(c, s, 90), w.name.v, w.name.n, NULL, &now) && now >= 0) {
        Edit e = with_chosen(EDIT_LETTER_PICK);
        e.node = w.id.v[now];
        change(l, e);
        nodes.n = 0;
    }
    cut_top(c, dp(ROW_GAP));
    int all = among(&w, origin_usual(o, on.cp));
    snprintf(s, sizeof s, tr("letters.all"), one);
    if (dropdown(ui_id("all", 0), labelled(c, s, 90), w.name.v, w.name.n, NULL, &all)) { change(l, (Edit){ .kind = EDIT_LETTER_ALL, .a = (int)on.cp, .node = w.id.v[all] }); nodes.n = 0; }
    cut_top(c, dp(ROW_GAP));
    if (!f) {
        snprintf(s, sizeof s, tr("letters.draw"), one);
        if (button(ui_id("draw", 0), cut_top(c, dp(BUTTON_H)), s, BUTTON_PRIMARY, true)) {
            Edit e = with_chosen(EDIT_LETTER_NEW);
            e.b = 2;
            change(l, e);
            nodes.n = 0;
        }
    } else {
        Rect row = cut_top(c, dp(ROW_H));
        if (small_button(ui_id("delete", 0), cut_right(&row, dp(ROW_H)), "trash", tr("letters.delete"), true)) { change(l, (Edit){ .kind = EDIT_LETTER_DELETE, .node = f->id }); let_go(); }
        if (small_button(ui_id("another", 0), cut_right(&row, dp(ROW_H)), "copy", tr("letters.another"), true)) {
            Edit e = with_chosen(EDIT_LETTER_NEW);
            e.up = f->id;
            change(l, e);
            let_go();
        }
        cut_right(&row, dp(4));
        char name[48];
        str_copy(name, sizeof name, f->name);
        if (text_field(ui_id("name", (int)f->id), rect_inset(row, dp(1)), name, sizeof name, ALIGN_LEFT) && name[0] && strcmp(name, f->name)) {
            Form *n = form_new(f);
            str_copy(n->name, sizeof n->name, name);
            change(l, (Edit){ .kind = EDIT_LETTER_PUT, .form = n });
        }
    }
    cut_top(c, dp(8));
    vec_free(&w.name);
    vec_free(&w.id);
    return f;
}

/* ---- the plane ---- */

typedef struct { Rect r; float s, x, y; } Plane;        /* the pixels of one size, and where its 0, 0 is */

static Plane plane_of(Rect r, const Form *f)
{
    Plane p = { .r = r };
    float wide = fmax2((float)f->advance, .3f), fit = fmin2(rect_w(r) / (wide + .36f), rect_h(r) / 1.35f);
    p.s = fit * (float)look.zoom;
    p.x = (r.x0 + r.x1) / 2 - (wide / 2 + (float)look.x) * p.s;
    p.y = (r.y0 + r.y1) / 2 + (.32f - (float)look.y) * p.s;
    return p;
}
static float sx(const Plane *p, double x) { return p->x + (float)x * p->s; }
static float sy(const Plane *p, double y) { return p->y + (float)y * p->s; }

static bool is_on(u32 id) { for (int i = 0; i < nodes.n; i++) if (nodes.v[i] == id) return true; return false; }
static int node_of(const Form *f, u32 id) { for (int i = 0; i < f->nodes; i++) if (f->node[i].id == id) return i; return -1; }
static bool pulls(const FormNode *n, int part) { return n->p[part][0] != n->p[NODE_AT][0] || n->p[part][1] != n->p[NODE_AT][1]; }

static void toggle_node(u32 id)
{
    for (int i = 0; i < nodes.n; i++) if (nodes.v[i] == id) { vec_remove(&nodes, i); return; }
    vec_push(&nodes, id);
}

/* What is under the mouse: what pulls from those that are chosen goes first. */
static int under(const Plane *p, const Form *f, int *part)
{
    float best = dp(8);
    int at = -1;
    for (int pass = 0; pass < 2 && at < 0; pass++)
        for (int i = 0; i < f->nodes; i++) for (int k = 0; k < 3; k++) {
            if ((k == NODE_AT) != pass || (!pass && (!is_on(f->node[i].id) || !pulls(&f->node[i], k)))) continue;
            float d = hypotf(sx(p, f->node[i].p[k][0]) - in.x, sy(p, f->node[i].p[k][1]) - in.y);
            if (d < best) { best = d; at = i; *part = k; }
        }
    return at;
}

/* What goes to the project is also what is seen, without waiting for it. */
static void put(const Layer *l, Form *f)
{
    form_free(draft);
    draft = form_ref(f);
    draft_since = clock_now();
    change(l, (Edit){ .kind = EDIT_LETTER_PUT, .form = f, .gesture = ui_gesture() });
    ui_dirty_all();
}

static void drop_nodes(const Layer *l, const Form *f)
{
    u8 *gone = mem_alloc((size_t)f->nodes + 1);
    bool any = false;
    for (int i = 0; i < f->nodes; i++) any |= gone[i] = is_on(f->node[i].id);
    if (any) {
        Form *n = form_new(f);
        form_drop(n, gone);
        nodes.n = 0;
        put(l, n);
    }
    mem_free(gone);
}

static void nudge(const Layer *l, const Form *f, double dx, double dy)
{
    if (!nodes.n) return;
    double by = in.shift ? .05 : .005;
    Form *n = form_new(f);
    for (int i = 0; i < n->nodes; i++) if (is_on(n->node[i].id)) form_drag(n, i, NODE_AT, n->node[i].p[NODE_AT][0] + dx * by, n->node[i].p[NODE_AT][1] + dy * by, false);
    put(l, n);
}

static void plane_keys(const Layer *l, const Form *f)
{
    if (ui_key_hit(VK_DELETE) || ui_key_hit(VK_BACK)) { drop_nodes(l, f); return; }
    if (ui_key_hit(VK_ESCAPE)) { if (nodes.n) nodes.n = 0; else ui_set_focus(0); ui_dirty_all(); }
    if (ui_key_hit(VK_LEFT)) { nudge(l, f, -1, 0); return; }
    if (ui_key_hit(VK_RIGHT)) { nudge(l, f, 1, 0); return; }
    if (ui_key_hit(VK_UP)) { nudge(l, f, 0, -1); return; }
    if (ui_key_hit(VK_DOWN)) { nudge(l, f, 0, 1); return; }
    if (in.ctrl && ui_key_hit('A')) { nodes.n = 0; for (int i = 0; i < f->nodes; i++) vec_push(&nodes, f->node[i].id); ui_dirty_all(); }
    while (in.nkeys) {                  /* the others are for the program, as if nobody had the keyboard */
        int vk = in.keys[0];
        ui_key_hit(vk);
        if (!command_key(vk, in.ctrl, in.shift) && !in.ctrl && !in.shift) tool_key(vk);
    }
}

/* The mouse has just been pressed. */
static void take(const Plane *p, const Layer *l, const Form *f, bool twice)
{
    int part = NODE_AT, i = under(p, f, &part), before;
    double x = (in.x - p->x) / p->s, y = (in.y - p->y) / p->s, t;
    form_free(held.from);
    memset(&held, 0, sizeof held);
    held.layer = l->id;
    held.x = x;
    held.y = y;
    if (i >= 0 && part == NODE_AT) {
        u32 id = f->node[i].id;
        if (twice || in.alt) {
            Form *n = form_new(f);
            form_set_smooth(n, i, !form_smooth(f, i));
            nodes.n = 0;
            vec_push(&nodes, id);
            put(l, n);
            return;
        }
        if (in.shift || in.ctrl) { toggle_node(id); return; }
        if (!is_on(id)) { nodes.n = 0; vec_push(&nodes, id); }
        held.what = NODES;
    } else if (i >= 0) {
        held.what = PULL;
        held.part = part;
        held.node = f->node[i].id;
    } else if (twice && form_closest(f, x, y, &before, &t) * p->s < dp(8) && t > .001 && t < .999) {
        Form *n = form_new(f);
        int at = form_split(n, before, t);
        nodes.n = 0;
        vec_push(&nodes, n->node[at].id);
        put(l, n);
        return;
    } else if (fabsf(in.x - sx(p, f->advance)) < dp(5)) held.what = ADVANCE;
    else {
        held.what = BOX;
        if (!in.shift && !in.ctrl) nodes.n = 0;
        return;
    }
    held.from = form_new(f);
}

static void drag(const Plane *p, const Layer *l)
{
    double x = (in.x - p->x) / p->s, y = (in.y - p->y) / p->s, dx = x - held.x, dy = y - held.y;
    if (held.what == BOX || !held.what || held.layer != l->id) return;
    if (!held.moved && hypot(dx, dy) * p->s < dp(2)) return;
    held.moved = true;
    if (in.shift && held.what == NODES) { if (fabs(dx) > fabs(dy)) dy = 0; else dx = 0; }
    Form *n = form_new(held.from);
    if (held.what == ADVANCE) n->advance = fmin(100, fmax(0, held.from->advance + dx));
    for (int i = 0; i < n->nodes; i++) {
        const FormNode *w = &held.from->node[i];
        if (held.what == NODES && is_on(w->id)) form_drag(n, i, NODE_AT, w->p[NODE_AT][0] + dx, w->p[NODE_AT][1] + dy, false);
        if (held.what == PULL && w->id == held.node) form_drag(n, i, held.part, w->p[held.part][0] + dx, w->p[held.part][1] + dy, in.alt);
    }
    if (draft && form_same(draft, n)) { form_free(n); return; }
    put(l, n);
}

static void release(const Plane *p, const Form *f)
{
    if (held.what == BOX) {
        double x0 = fmin(held.x, (in.x - p->x) / p->s), x1 = fmax(held.x, (in.x - p->x) / p->s), y0 = fmin(held.y, (in.y - p->y) / p->s), y1 = fmax(held.y, (in.y - p->y) / p->s);
        for (int i = 0; i < f->nodes; i++) {
            const double *q = f->node[i].p[NODE_AT];
            if (q[0] >= x0 && q[0] <= x1 && q[1] >= y0 && q[1] <= y1 && !is_on(f->node[i].id)) vec_push(&nodes, f->node[i].id);
        }
    }
    draft_since = clock_now();
    form_free(held.from);
    memset(&held, 0, sizeof held);
    ui_dirty_all();
}

static void zoom(const Plane *p, float by)
{
    double was = look.zoom, k;
    look.zoom = fmin(200, fmax(.2, look.zoom * by));
    k = look.zoom / was;
    /* the place under the mouse stays */
    look.x += (in.x - (p->r.x0 + p->r.x1) / 2) / p->s * (1 - 1 / k);
    look.y += (in.y - (p->r.y0 + p->r.y1) / 2) / p->s * (1 - 1 / k);
    ui_dirty_all();
}

static void knob(float x, float y, float r, bool round, u32 color)
{
    draw_rect((Rect){ x - r - 1, y - r - 1, x + r + 1, y + r + 1 }, round ? r + 1 : dp(1), 0x90000000);
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, round ? r : dp(1), color);
}

static void plane(Rect r, const Layer *l, const Form *f)
{
    u32 id = ui_id("plane", 0);
    Plane p = plane_of(r, f);
    Act a = ui_act(id, r);
    bool over = ui_over(r);
    if (over && in.pressed[MOUSE_MIDDLE] && !in.down[MOUSE_LEFT]) {
        look.panning = true;
        look.mx = in.x;
        look.my = in.y;
        if (in.clicks == 2) { look.zoom = 1; look.x = look.y = 0; p = plane_of(r, f); }
        ui_grab(id);
    }
    if (look.panning) {
        look.x -= (in.x - look.mx) / p.s;
        look.y -= (in.y - look.my) / p.s;
        look.mx = in.x;
        look.my = in.y;
        if (!in.down[MOUSE_MIDDLE]) look.panning = false;
        p = plane_of(r, f);
        ui_dirty_all();
    } else {
        if (a.pressed) { ui_set_focus(id); take(&p, l, f, a.twice); }
        if (a.held) drag(&p, l);
        if (held.what && !in.down[MOUSE_LEFT]) release(&p, f);
        if (a.menu) {
            int part, i = under(&p, f, &part);
            if (i >= 0 && part == NODE_AT) { nodes.n = 0; vec_push(&nodes, f->node[i].id); drop_nodes(l, f); }
        }
        if (ui_focus() == id && !held.what) plane_keys(l, draft ? draft : f);
    }
    if (draft) f = draft;
    clip_push(r);
    draw_rect(r, dp(3), theme.pasteboard);
    /* where it stands, where it begins and where the next one does */
    u32 faint = color_alpha(theme.text, .18f);
    float base = floorf(p.y), end = floorf(sx(&p, f->advance));
    bool near_end = held.what == ADVANCE || (a.hot && !held.what && fabsf(in.x - end) < dp(5));
    draw_rect((Rect){ r.x0, base, r.x1, base + 1 }, 0, faint);
    draw_rect((Rect){ floorf(p.x), r.y0, floorf(p.x) + 1, r.y1 }, 0, faint);
    draw_rect((Rect){ end, r.y0, end + (near_end ? dp(2) : 1), r.y1 }, 0, near_end ? theme.accent : color_alpha(theme.accent, .5f));
    form_draw(r, f, p.x, p.y, p.s, color_alpha(theme.text, .34f));
    Path line = { 0 };
    path_reset(&line, .3f / p.s);
    form_outline(f, &line);
    for (int i = 0; i < line.sub.n; i++) {
        const Sub *s = &line.sub.v[i];
        for (int k = 0; k < s->n; k++) {
            Pt u = line.pt.v[s->first + k], v = line.pt.v[s->first + (k + 1) % s->n];
            draw_line(sx(&p, u.x), sy(&p, u.y), sx(&p, v.x), sy(&p, v.y), dp(1.2f), theme.text);
        }
    }
    path_free(&line);
    int part = NODE_AT, hot = a.hot && !held.what && !look.panning ? under(&p, f, &part) : -1;
    for (int i = 0; i < f->nodes; i++) {
        const FormNode *n = &f->node[i];
        if (!is_on(n->id)) continue;
        for (int k = 0; k < 3; k += 2) {
            if (!pulls(n, k)) continue;
            float x = sx(&p, n->p[k][0]), y = sy(&p, n->p[k][1]);
            draw_line(sx(&p, n->p[NODE_AT][0]), sy(&p, n->p[NODE_AT][1]), x, y, dp(1), theme.accent);
            knob(x, y, dp(hot == i && part == k ? 4 : 3), true, theme.accent);
        }
    }
    for (int i = 0; i < f->nodes; i++) {
        const FormNode *n = &f->node[i];
        float x = sx(&p, n->p[NODE_AT][0]), y = sy(&p, n->p[NODE_AT][1]);
        if (x < r.x0 - dp(6) || x > r.x1 + dp(6) || y < r.y0 - dp(6) || y > r.y1 + dp(6)) continue;
        knob(x, y, dp(hot == i && part == NODE_AT ? 4 : 3), form_smooth(f, i), is_on(n->id) ? theme.accent : 0xFFFFFFFF);
    }
    if (held.what == BOX) draw_rect((Rect){ fmin2(sx(&p, held.x), in.x), fmin2(sy(&p, held.y), in.y), fmax2(sx(&p, held.x), in.x), fmax2(sy(&p, held.y), in.y) }, 0, color_alpha(theme.accent, .18f));
    if (look.panning || held.what == NODES) ui_set_cursor(CURSOR_MOVE);
    else if (hot >= 0) ui_set_cursor(CURSOR_HAND);
    else if (near_end) ui_set_cursor(CURSOR_WE);
    else if (a.hot) ui_set_cursor(CURSOR_CROSS);
    clip_pop();
}

/* ---- numbers ---- */

static void ran(bool ok, const char *out, const ScriptError *e, void *user)
{
    char why[256];
    (void)out; (void)user;
    if (!ok) { session_why(e, why, sizeof why); notice_say(why, true); }
    ui_dirty_all();
}

/* What it is worth, or the formula it follows: any of the two may be written. */
static void value_field(Rect r, const char *tip, u32 id, const char *prop, double v)
{
    const Project *p = project_current();
    int b = rules_bind(p->rules, id, prop);
    char s[256], was[256];
    snprintf(s, sizeof s, "%.4g", v + 0.);
    if (b >= 0) {
        StrBuf f = { 0 };
        host_show(p, p->rules->bind.v[b].formula, &f);
        bool whole = f.n < sizeof s;
        if (whole) str_copy(s, sizeof s, f.n ? f.s : "");
        sb_free(&f);
        if (!whole) return;
    }
    str_copy(was, sizeof was, s);
    u32 at = ui_id(prop, (int)id);
    if (b >= 0) draw_rect(r, dp(3), color_mix(theme.surface, theme.accent, .35f));
    ui_tip(at, r, tip);
    if (!typed_number(at, rect_inset(r, dp(1)), s, sizeof s, ALIGN_LEFT) || !strcmp(s, was)) return;
    /* 0,5 is .5, as in all the others */
    char *comma = strchr(s, ',');
    if (comma && strspn(s, "0123456789,-. ") == strlen(s)) *comma = '.';
    StrBuf t = { 0 };
    sb_printf(&t, "@%u.%s = %s", (unsigned)id, prop, s[0] ? s : "0");
    session_run(t.s, ran, NULL);
    sb_free(&t);
}

static void numbers(Rect *c, const Layer *l, const Form *f)
{
    int i = nodes.n == 1 ? node_of(f, nodes.v[0]) : -1;
    if (i < 0) {
        value_field(labelled(c, tr("letters.advance"), 90), tr("letters.advance.hint"), f->id, "advance", f->advance);
        cut_top(c, dp(ROW_GAP));
        return;
    }
    static const char *const rows[] = { "letters.before", "letters.node", "letters.after" };
    static const char *const props[3][2] = { { "in_x", "in_y" }, { "x", "y" }, { "out_x", "out_y" } };
    const FormNode *n = &f->node[i];
    for (int k = 0; k < 3; k++) {
        int part = k == 0 ? NODE_AT : k == 1 ? NODE_IN : NODE_OUT;
        Rect row = labelled(c, tr(rows[part]), 90);
        float half = floorf((rect_w(row) - dp(4)) / 2);
        char tip[96];
        for (int q = 0; q < 2; q++) {
            snprintf(tip, sizeof tip, "%s: %s", tr(rows[part]), q ? "y" : "x");
            value_field(cut_left(&row, half), tip, n->id, props[part][q], n->p[part][q]);
            cut_left(&row, dp(4));
        }
        cut_top(c, dp(ROW_GAP));
    }
    bool smooth = form_smooth(f, i), now = smooth;
    toggle(ui_id("smooth", 0), cut_top(c, dp(20)), tr("letters.smooth"), &now);
    if (now != smooth) { Form *m = form_new(f); form_set_smooth(m, i, now); put(l, m); }
    cut_top(c, dp(ROW_GAP));
}

/* ---- */

static const Layer *text_now(void)
{
    const Canvas *c = project_canvas();
    const Layer *l = c ? canvas_layer(c) : NULL;
    return l && l->origin && l->origin->kind == ORIGIN_TEXT ? l : NULL;
}

static void draw(Rect r, void *user)
{
    (void)user;
    const Layer *l = text_now();
    r = rect_inset(r, dp(8));
    const char *text = l && l->origin->text ? l->origin->text : "";
    if (l) tidy(l, text);
    if (!l || !on.cp) {
        draw_paragraph(r, TEXT_SMALL, theme.muted, tr("letters.none"), true);
        plane_was = list_was = (Rect){ 0 };
        let_go();
        return;
    }
    const Form *f = origin_form(l->origin, on.at.v[on.at.n - 1], on.cp);
    if (draft && (!f || f->id != draft->id || (!held.what && (form_same(f, draft) || clock_now() - draft_since > .5)))) { form_free(draft); draft = NULL; }
    if (draft && !held.what) ui_wake_after(.1);
    if (held.what && (!f || held.layer != l->id)) let_go();
    /* these two turn the wheel before the panel does */
    if (f && ui_over(plane_was) && in.wheel != 0) { Plane p = plane_of(plane_was, draft ? draft : f); zoom(&p, powf(1.2f, in.wheel)); in.wheel = 0; }
    float wheel = ui_over(list_was) && list_scroll.height > rect_h(list_was) ? in.wheel : 0;
    if (wheel != 0) in.wheel = 0;

    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0;
    if (wheel != 0) in.wheel = wheel;
    list_was = cut_top(&c, (float)cell_rows(c, text) * dp(CELL));
    Typeface *face = text_face(l->origin);
    cells(list_was, l->origin, text, face);
    typeface_free(face);
    in.wheel = wheel != 0 ? 0 : in.wheel;
    cut_top(&c, dp(8));
    f = choosing(&c, l);
    if (f) {
        for (int i = nodes.n - 1; i >= 0; i--) if (node_of(draft ? draft : f, nodes.v[i]) < 0) vec_remove(&nodes, i);
        /* what is under it always takes the same, whether a node is chosen or not: the plane cannot change while it is held */
        float hint = draw_paragraph(c, TEXT_SMALL, theme.muted, tr("letters.hint"), false), one = dp(ROW_H) + dp(ROW_GAP);
        float foot = fmax2(one + hint, 3 * one + dp(20) + dp(ROW_GAP)), high = fclamp(rect_h(view) - (c.y0 - top) - foot - dp(8), dp(170), dp(900));
        plane_was = cut_top(&c, floorf(fmin2(high, fmax2(dp(170), rect_w(c) * 1.4f))));
        plane(plane_was, l, draft ? draft : f);
        cut_top(&c, dp(8));
        Rect low = cut_top(&c, foot);
        numbers(&low, l, draft ? draft : f);
        if (nodes.n != 1) draw_paragraph(low, TEXT_SMALL, theme.muted, tr("letters.hint"), true);
    } else {
        plane_was = (Rect){ 0 };
        cut_top(&c, draw_paragraph(c, TEXT_SMALL, theme.muted, tr("letters.choose.hint"), true));
    }
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}

u32 letters_chosen(const Canvas *c)
{
    const Layer *l = canvas_layer(c);
    if (!seen || l->id != on.layer || !l->origin || !on.at.n) return 0;
    const Form *f = origin_form(l->origin, on.at.v[on.at.n - 1], on.cp);
    if (!f) return 0;
    return nodes.n == 1 && node_of(f, nodes.v[0]) >= 0 ? nodes.v[0] : f->id;
}

static void visible(bool is) { seen = is; if (!is) let_go(); }

void panel_letters_register(void)
{
    panel_add(&(Panel){ .id = "letters", .works = true, .title = "panel.letters", .icon = "letters", .home = HOME_BESIDE, .size = 320, .draw = draw, .visible = visible });
}
