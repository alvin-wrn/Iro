#include "doc/shape.h"
#include "script/host.h"
#include "doc/transform.h"
#include "doc/halo.h"
#include "doc/refs.h"
#include "color/palette.h"
#include "files/resources.h"
#include "media/fonts.h"
#include "media/media.h"
#include "platform/win.h"

#define IS(s) (!strcmp(name, s))
#define NUMBER(n) do { *out = v_number(n); return true; } while (0)
#define YES(on) do { *out = v_bool(on); return true; } while (0)
#define WORDS(t) do { *out = v_text(script_arena(s), t); return true; } while (0)
#define LIST(k) do { *out = v_thing(k, t.id, 1); return true; } while (0)
#define THING(k, i) do { u32 id_ = (i); *out = id_ ? v_thing(k, id_, 0) : v_none(); return true; } while (0)

const char *const guide_words[] = { "line", "arc", "curve" };
static const char *const stand_words[TEXT_STANDS] = { "top", "middle", "bottom", "spread" }, *const flow_words[TEXT_FLOWS] = { "across", "down", "upright" }, *const column_words[2] = { "left", "right" };
const char *const align_words[TEXT_ALIGNS] = { "left", "center", "right" };

/* ---- kinds of values ---- */

bool is_color(Script *s, const Value *v, const char *what, u32 *out)
{
    if (v->kind != V_COLOR) return script_fail(s, "script.need.color", what);
    *out = v->as.color;
    return true;
}

int which_of(Script *s, const Value *v, const char *const *ids, int n, const char *what)
{
    if (v->kind == V_TEXT) for (int i = 0; i < n; i++) if (!strcmp(ids[i], v->as.s)) return i;
    StrBuf t = { 0 };
    sb_printf(&t, "%s: ", what);
    for (int i = 0; i < n; i++) sb_printf(&t, i ? ", %s" : "%s", ids[i]);
    script_fail(s, "script.one.of", t.s);
    sb_free(&t);
    return -1;
}

bool points_of(Script *s, const Value *v, int least, double (**pt)[3], int *n)
{
    if (v->kind != V_LIST || v->as.list->n < least) return script_fail(s, "script.need.points", "");
    *n = v->as.list->n;
    *pt = arena_alloc(script_arena(s), (size_t)(*n + 1) * sizeof **pt);
    for (int i = 0; i < *n; i++) {
        const Value *p = &v->as.list->v[i];
        (*pt)[i][2] = 1;
        if (p->kind != V_LIST || p->as.list->n < 2) return script_fail(s, "script.need.points", "");
        for (int k = 0; k < imin(3, p->as.list->n); k++) if (!script_number(s, &p->as.list->v[k], "[x, y]", &(*pt)[i][k])) return false;
    }
    return true;
}

/* ---- the document ---- */

static bool get_project(Script *s, const Project *p, const char *name, Value *out)
{
    if (IS("name")) WORDS(p->name);
    if (IS("dpi")) NUMBER(p->dpi);
    if (IS("aspect")) NUMBER(p->aspect);
    if (IS("mode")) WORDS(color_mode_ids[p->mode]);
    if (IS("unit")) WORDS(unit_names[p->unit]);
    if (IS("canvas")) THING(T_CANVAS, p->canvas.v[p->active]->id);
    if (IS("canvases")) { *out = v_thing(T_CANVASES, p->id, 1); return true; }
    return false;
}

static bool set_project(Script *s, const Project *p, const char *name, const Value *v)
{
    Edit e = { .kind = EDIT_PROJECT, .a = p->mode, .b = p->print, .c = p->unit };
    const char *t;
    int k;
    if (IS("name")) { if (!script_text(s, v, name, &t)) return false; str_copy(e.text, sizeof e.text, t); }
    else if (IS("dpi")) { if (!script_number(s, v, name, &e.v)) return false; }
    else if (IS("aspect")) { if (!script_number(s, v, name, &e.m[0])) return false; }
    else if (IS("mode")) { if ((k = which_of(s, v, color_mode_ids, CM_COUNT, name)) < 0) return false; e.a = k; }
    else if (IS("unit")) { if ((k = which_of(s, v, unit_names, UNIT_COUNT, name)) < 0) return false; e.c = k; }
    else if (IS("canvas")) {
        if (v->kind != V_THING || v->as.thing.kind != T_CANVAS) return script_fail(s, "script.need.thing", name);
        return host_edit(s, (Edit){ .kind = EDIT_CANVAS_CHOOSE, .canvas = v->as.thing.id }, false);
    }
    else return false;
    return host_edit(s, e, false);
}

/* Which references are seen: "all", or a list of ref_ids; none hides them. */
static bool get_refs(Script *s, int marks, Value *out)
{
    *out = v_list(script_arena(s));
    for (int i = 0; i < REF_GROUPS; i++) if (marks >> i & 1) v_push(out, v_text(script_arena(s), ref_ids[i]));
    return true;
}

static bool set_refs(Script *s, const Spot *o, u32 node, int now, const Value *v)
{
    int marks = 0, many = v->kind == V_LIST ? v->as.list->n : 1;
    for (int i = 0; i < many; i++) {
        const Value *a = v->kind == V_LIST ? &v->as.list->v[i] : v;
        if (a->kind == V_NONE || a->kind == V_BOOL) { marks |= v_true(a) ? REFS_ALL : 0; continue; }
        if (a->kind == V_TEXT && !strcmp(a->as.s, "all")) { marks = REFS_ALL; continue; }
        int k = which_of(s, a, ref_ids, REF_GROUPS, "references");
        if (k < 0) return false;
        marks |= 1 << k;
    }
    return marks == now || host_edit(s, (Edit){ .kind = EDIT_NODE_REFS, .canvas = o->c->id, .node = node, .a = marks }, true);
}

static bool get_canvas(Script *s, Thing t, const Spot *o, const char *name, Value *out)
{
    const Canvas *c = o->c;
    int box[4];
    if (IS("name")) WORDS(c->name);
    if (IS("width")) NUMBER(c->w);
    if (IS("height")) NUMBER(c->h);
    if (IS("index")) NUMBER(o->at);
    if (IS("paper")) { *out = c->paper ? v_color(c->paper) : v_none(); return true; }
    if (IS("active")) THING(T_LAYER, canvas_layer(c)->id);
    if (IS("project")) THING(T_PROJECT, o->p->id);
    if (IS("canvases")) { *out = v_thing(T_CANVASES, t.id, 1); return true; }
    if (IS("layers")) LIST(T_LAYERS);
    if (IS("guides")) LIST(T_GUIDES);
    if (IS("groups")) LIST(T_GROUPS);
    if (IS("relations")) LIST(T_RELATIONS);
    if (IS("references")) return get_refs(s, c->marks, out);
    if (IS("weight")) LIST(T_WEIGHT);
    if (IS("lines")) LIST(T_LINES);
    if (IS("colors")) LIST(T_COLORS);
    if (IS("selection")) {
        if (!c->selected || !cover_bounds(c->selected, box)) { *out = v_none(); return true; }
        *out = v_list(script_arena(s));
        v_push(out, v_number(box[0]));
        v_push(out, v_number(box[1]));
        v_push(out, v_number(box[2] - box[0]));
        v_push(out, v_number(box[3] - box[1]));
        return true;
    }
    return IS("dpi") || IS("unit") || IS("mode") ? get_project(s, o->p, name, out) : false;
}

static bool set_canvas(Script *s, const Spot *o, const char *name, const Value *v)
{
    const Canvas *c = o->c;
    Edit e = { .canvas = c->id };
    const char *t;
    double n;
    if (IS("references")) return set_refs(s, o, 0, c->marks, v);
    if (IS("name")) { e.kind = EDIT_CANVAS_NAME; if (!script_text(s, v, name, &t)) return false; str_copy(e.text, sizeof e.text, t); }
    else if (IS("width") || IS("height")) {
        if (!script_number(s, v, name, &n)) return false;
        n = fmin(CANVAS_MOST, fmax(1, floor(n + .5)));
        e.kind = EDIT_CANVAS_SIZE;
        e.a = *name == 'w' ? (int)n : c->w;
        e.b = *name == 'h' ? (int)n : c->h;
    }
    else if (IS("index")) { if (!script_number(s, v, name, &n)) return false; e.kind = EDIT_CANVAS_ORDER; e.a = (int)fmin(1e6, fmax(0, n)); }
    else if (IS("paper")) { u32 k = 0; if (v->kind != V_NONE && !is_color(s, v, name, &k)) return false; e.kind = EDIT_CANVAS_PAPER; e.a = (int)k; }
    else if (IS("active")) {
        if (v->kind != V_THING || v->as.thing.kind != T_LAYER) return script_fail(s, "script.need.thing", name);
        e.kind = EDIT_LAYER_CHOOSE;
        e.layer = v->as.thing.id;
    }
    else if (IS("dpi") || IS("unit") || IS("mode")) return set_project(s, o->p, name, v);
    else return false;
    return host_edit(s, e, false);
}

/* ---- what every thing of the list of layers has ---- */

static bool get_node(Script *s, const Spot *o, u32 id, const char *name, const char *called, bool hidden, bool locked, Value *out)
{
    if (IS("name")) WORDS(called);
    if (IS("visible")) YES(!hidden);
    if (IS("hidden")) YES(hidden);
    if (IS("locked")) YES(locked);
    if (IS("canvas")) THING(T_CANVAS, o->c->id);
    if (IS("parent")) {
        u32 up = o->c->tree.v[nest_find(o->c, id)].up;
        THING(canvas_find_layer(o->c, up) >= 0 ? T_LAYER : T_GROUP, up);
    }
    return false;
}

static bool set_node(Script *s, const Spot *o, u32 id, const char *name, const Value *v)
{
    Edit e = { .canvas = o->c->id, .node = id };
    const char *t;
    if (IS("name")) { e.kind = EDIT_NODE_NAME; if (!script_text(s, v, name, &t)) return false; str_copy(e.text, sizeof e.text, t); }
    else if (IS("visible") || IS("hidden")) { e.kind = EDIT_NODE_HIDDEN; e.a = v_true(v) == (*name == 'h'); }
    else if (IS("locked")) { e.kind = EDIT_NODE_LOCKED; e.a = v_true(v); }
    else if (IS("parent")) {
        if (v->kind != V_NONE && (v->kind != V_THING || (v->as.thing.kind != T_GROUP && v->as.thing.kind != T_LAYER))) return script_fail(s, "script.need.thing", name);
        int at = nest_find(o->c, id);
        e.kind = EDIT_NODE_MOVE;
        e.up = v->kind == V_THING ? v->as.thing.id : 0;
        if (o->c->tree.v[at].up == e.up) return true;
        if (!e.up && o->c->tree.n && o->c->tree.v[0].id != id) e.before = o->c->tree.v[0].id;
    }
    else return false;
    return host_edit(s, e, false);
}

/* ---- layers ---- */

static void place_of(const Layer *l, double o[4])
{
    int box[4];
    if (!store_bounds(l->store, box)) memset(box, 0, sizeof box);
    o[0] = box[0] + l->rest[0];
    o[1] = box[1] + l->rest[1];
    o[2] = box[2] - box[0];
    o[3] = box[3] - box[1];
}

/* What it is made of, looked at here and there when it is big. */
static bool get_palette(Script *s, const Layer *l, Value *out)
{
    u32 color[5];
    const Store *o = l->store;
    int full = 0;
    *out = v_list(script_arena(s));
    if (!o) return true;
    for (int i = 0; i < o->w * o->h; i++) full += o->at[i] != NULL;
    int step = 1;
    while ((double)full * TILE * TILE / ((double)step * step) > 200000) step++;
    Palette *p = palette_new();
    for (int i = 0; i < o->w * o->h; i++) {
        if (!o->at[i]) continue;
        for (int y = step / 2; y < TILE; y += step) for (int x = step / 2; x < TILE; x += step) palette_add(p, o->at[i]->px[y * TILE + x]);
    }
    int n = palette_take(p, color, COUNT(color));
    palette_free(p);
    for (int i = 0; i < n; i++) v_push(out, v_color(color[i]));
    return true;
}

static bool image_where(const Project *p, const Origin *o, char *out, size_t cap)
{
    for (int i = 0; i < p->res.n; i++) if (!strcmp(p->res.v[i].name, o->res)) { resource_where(p, &p->res.v[i], out, cap); return true; }
    return false;
}

/* Another picture in the same place: as high as it was, and with the same middle. */
static bool set_image(Script *s, const Spot *o, const char *path)
{
    char now[1024], full[1024];
    const char *why;
    double dpi;
    Origin like = *o->l->origin;
    wchar_t *w = utf8_to_wide(path), all[1024];
    DWORD n = GetFullPathNameW(w, COUNT(all), all, NULL);
    mem_free(w);
    if (!n || n >= COUNT(all)) return script_fail(s, "script.no.name", path);
    char *u = wide_to_utf8(all);
    str_copy(full, sizeof full, u);
    mem_free(u);
    if (image_where(o->p, &like, now, sizeof now) && !_stricmp(now, full)) return true;
    int wide = like.w, high = like.h;
    if (strlen(full) >= sizeof ((Edit *)0)->path) return script_fail(s, "script.no.name", path);
    if (!placed_load(full, &like.w, &like.h, &dpi, &why)) return script_fail(s, why, path);
    double k = (double)high / like.h;
    const double to[9] = { k, 0, (wide - k * like.w) / 2, 0, k, (high - k * like.h) / 2 };     /* with its middle where it was */
    Affine was;
    memcpy(was.m, like.m, sizeof was.m);
    was = affine_after(&was, to);
    memcpy(like.m, was.m, sizeof like.m);
    if (!like.m[1] && !like.m[3] && !affine_bends(like.m)) { like.m[2] = floor(like.m[2] + .5); like.m[5] = floor(like.m[5] + .5); }
    like.res[0] = 0;
    Edit e = { .kind = EDIT_LAYER_ORIGIN, .canvas = o->c->id, .layer = o->l->id, .a = 1, .origin = origin_new(&like, NULL) };
    e.store = placed_draw(full, e.origin, o->c->tw, o->c->th);
    str_copy(e.path, sizeof e.path, full);
    placed_forget();
    return host_edit(s, e, true);
}

static bool get_shape(Script *s, Thing t, const Origin *w, const char *name, Value *out)
{
    if (IS("color")) { *out = w->color >> 24 ? v_color(w->color) : v_none(); return true; }
    if (IS("stroke")) { *out = w->line > 0 ? v_color(w->ink) : v_none(); return true; }
    if (IS("stroke_width")) NUMBER(w->line);
    if (IS("cap")) WORDS(cap_ids[w->cap]);
    if (IS("join")) WORDS(join_ids[w->join]);
    if (IS("round")) NUMBER(w->round);
    if (IS("nodes")) LIST(T_NODES);
    if (IS("path")) {
        StrBuf d = { 0 };
        form_write(origin_shape(w), &d);
        *out = v_text(script_arena(s), d.n ? d.s : "");
        sb_free(&d);
        return true;
    }
    return false;
}

static bool set_shape(Script *s, const Spot *o, const char *name, const Value *v)
{
    Origin like = *o->l->origin;
    double n = 0;
    int k;
    u32 c = 0;
    if (IS("color")) {
        if (v->kind != V_NONE && !is_color(s, v, name, &c)) return false;
        if (like.color == c) return true;
        like.color = c;
    } else if (IS("stroke")) {
        if (v->kind != V_NONE && !is_color(s, v, name, &c)) return false;
        if (!c ? !(like.line > 0) : like.line > 0 && like.ink == c) return true;
        if (!c) like.line = 0; else { like.ink = c; if (!(like.line > 0)) like.line = 1; }
    } else if (IS("stroke_width") || IS("round")) {
        double *to = IS("round") ? &like.round : &like.line;
        if (!script_number(s, v, name, &n)) return false;
        n = fmin(1e5, fmax(0, n));
        if (*to == n) return true;
        *to = n;
        if (!(like.ink >> 24)) like.ink = 0xFF000000u;
    } else if (IS("cap")) { if ((k = which_of(s, v, cap_ids, CAPS, name)) < 0) return false; if ((int)like.cap == k) return true; like.cap = (LineCap)k; }
    else if (IS("join")) { if ((k = which_of(s, v, join_ids, JOINS, name)) < 0) return false; if ((int)like.join == k) return true; like.join = (LineJoin)k; }
    else if (IS("path")) {
        const char *t;
        StrBuf now = { 0 };                             /* the same nodes stay while it says the same */
        const Form *was = origin_shape(&like);
        if (!script_text(s, v, name, &t)) return false;
        form_write(was, &now);
        bool same = !strcmp(now.n ? now.s : "", t);
        sb_free(&now);
        if (same) return true;
        Form *f = form_read_as(t, true);
        if (!f) return script_fail(s, "script.arguments", name);
        f->id = was->id;
        return host_edit(s, (Edit){ .kind = EDIT_LETTER_PUT, .canvas = o->c->id, .layer = o->l->id, .form = f }, true);
    } else return false;
    return host_edit(s, (Edit){ .kind = EDIT_LAYER_ORIGIN, .canvas = o->c->id, .layer = o->l->id, .a = 1, .origin = origin_new(&like, NULL) }, true);
}

static bool get_layer(Script *s, Thing t, const Spot *o, const char *name, Value *out)
{
    const Layer *l = o->l;
    const Origin *w = l->origin && l->origin->kind == ORIGIN_TEXT ? l->origin : NULL;
    static const char *const places[] = { "x", "y", "width", "height" };
    double place[4];
    for (int i = 0; i < 4; i++) if (IS(places[i])) { place_of(l, place); NUMBER(place[i]); }
    if (get_node(s, o, t.id, name, l->name, l->hidden, l->locked, out)) return true;
    if (IS("index")) NUMBER(o->at);
    if (IS("opacity")) NUMBER(l->opacity);
    if (IS("blend")) WORDS(blend_ids[l->blend]);
    if (IS("keep_alpha")) YES(l->keep_alpha);
    if (IS("guides")) LIST(T_GUIDES);
    if (IS("effects")) LIST(T_EFFECTS);
    if (IS("follow")) THING(T_LAYER, l->follow);
    if (IS("kind")) WORDS(l->live.of ? "mirror" : w ? "text" : l->origin && l->origin->kind == ORIGIN_SHAPE ? "shape" : l->origin ? "image" : "painted");
    if (IS("masked")) YES(l->mask != NULL);
    if (IS("references")) return get_refs(s, l->marks, out);
    if (IS("palette")) return get_palette(s, l, out);
    if (IS("path") && l->origin && l->origin->kind == ORIGIN_IMAGE) {
        char where[1024];
        if (image_where(o->p, l->origin, where, sizeof where)) WORDS(where); else WORDS("");
    }
    if (IS("mask_off")) YES(l->mask_off);
    if (IS("on_mask")) YES(l->on_mask);
    if (l->live.of) {
        if (IS("of")) THING(T_LAYER, l->live.of);
        if (IS("axis")) THING(T_GUIDE, l->live.axis);
        if (IS("mirror")) YES(l->live.flip);
        if (IS("angle")) NUMBER(l->live.angle);
        if (IS("scale")) NUMBER(l->live.size);
        if (IS("dx")) NUMBER(l->live.x);
        if (IS("dy")) NUMBER(l->live.y);
    }
    if (origin_shape(l->origin)) return get_shape(s, t, l->origin, name, out);
    if (!w) return false;
    if (IS("text")) WORDS(w->text ? w->text : "");
    if (IS("size")) NUMBER(w->size);
    if (IS("color")) { *out = v_color(w->color); return true; }
    if (IS("font")) WORDS(w->family);
    if (IS("style")) WORDS(w->style);
    if (IS("align")) WORDS(align_words[w->align]);
    if (IS("leading")) NUMBER(w->leading);
    if (IS("tracking")) NUMBER(w->tracking);
    if (IS("wrap")) NUMBER(w->wide);
    if (IS("letters")) LIST(T_LETTERS);
    if (IS("wrap_height")) NUMBER(w->high);
    if (IS("valign")) WORDS(stand_words[w->stand]);
    if (IS("flow")) WORDS(flow_words[w->flow]);
    if (IS("columns")) WORDS(column_words[w->rightward]);
    if (IS("fit")) YES(w->fill);
    if (IS("slide")) NUMBER(w->slide);
    if (IS("rise")) NUMBER(w->rise);
    if (IS("nodes") && origin_drawn(w)) LIST(T_NODES);
    if (IS("curve") || IS("frame")) {
        StrBuf d = { 0 };
        if (w->place != (*name == 'c' ? TEXT_ALONG : TEXT_INSIDE)) { *out = v_none(); return true; }
        form_write(w->rail, &d);
        *out = v_text(script_arena(s), d.n ? d.s : "");
        sb_free(&d);
        return true;
    }
    if (IS("fallbacks")) {
        *out = v_list(script_arena(s));
        for (int i = 0; i < w->spares; i++) {
            char is[200];
            snprintf(is, sizeof is, "%s/%s", w->spare[i].family, w->spare[i].style);
            v_push(out, v_text(script_arena(s), is));
        }
        return true;
    }
    return false;
}

/* An SVG path, a layer that is a drawing, or none. */
static bool set_rail(Script *s, const Spot *o, const char *name, const Value *v)
{
    const Origin *w = o->l->origin;
    TextPlace place = *name == 'c' ? TEXT_ALONG : TEXT_INSIDE;
    Form *f = NULL;
    if (v->kind == V_NONE) { if (w->place != place) return true; }
    else if (v->kind == V_THING) {
        Spot of;
        Affine a, back;
        const Form *is = host_find(o->p, v->as.thing.id, &of) && of.l && of.kind == T_LAYER ? origin_shape(of.l->origin) : NULL;
        memcpy(a.m, w->m, sizeof a.m);
        if (!is || !affine_invert(&a, &back)) return script_fail(s, "script.need.path", name);
        f = shape_through(is, affine_after(&back, of.l->origin->m).m);
    } else {
        const char *t;
        if (!script_text(s, v, name, &t)) return false;
        f = form_read_as(t, true);
        if (!f) return script_fail(s, "script.need.path", name);
    }
    if (f && w->place == place && w->rail) {
        if (form_same(f, w->rail)) { form_free(f); return true; }
        f->id = w->rail->id;                            /* and its nodes, while there are as many, are still themselves */
        for (int i = 0; f->nodes == w->rail->nodes && i < f->nodes; i++) f->node[i].id = w->rail->node[i].id;
    }
    Origin *made = origin_railed(w, place, f);
    form_free(f);
    return host_edit(s, (Edit){ .kind = EDIT_LAYER_ORIGIN, .canvas = o->c->id, .layer = o->l->id, .a = 1, .origin = made }, true);
}

/* "Family" or "Family/Style" each. */
static bool set_spares(Script *s, const Spot *o, const char *name, const Value *v)
{
    Origin like = *o->l->origin;
    int n = v->kind == V_NONE ? 0 : v->kind == V_LIST ? v->as.list->n : 1;
    Spare *all = mem_alloc((size_t)(n + 1) * sizeof *all);
    bool same = n == like.spares;
    for (int i = 0; i < n; i++) {
        const char *t;
        char where[520];
        if (!script_text(s, v->kind == V_LIST ? &v->as.list->v[i] : v, name, &t)) { mem_free(all); return false; }
        const char *cut = strrchr(t, '/');
        Spare *q = &all[i];
        str_copy(q->family, sizeof q->family, t);
        if (cut && cut - t < (int)sizeof q->family) q->family[cut - t] = 0;
        str_copy(q->style, sizeof q->style, cut ? cut + 1 : "Regular");
        if (!fonts_find(q->family, q->style, where, sizeof where, &q->face)) { script_fail(s, "script.no.font", t); mem_free(all); return false; }
        same = same && !_stricmp(q->family, like.spare[i].family) && !_stricmp(q->style, like.spare[i].style);
    }
    like.spare = all;
    like.spares = n;
    bool ok = same || host_edit(s, (Edit){ .kind = EDIT_LAYER_ORIGIN, .canvas = o->c->id, .layer = o->l->id, .a = 1, .origin = origin_new(&like, NULL) }, true);
    mem_free(all);
    return ok;
}

static bool set_text(Script *s, const Spot *o, const char *name, const Value *v)
{
    Origin like = *o->l->origin;
    const char *text = like.text, *t;
    double n = 0;
    int k;
    if (IS("curve") || IS("frame")) return set_rail(s, o, name, v);
    if (IS("fallbacks")) return set_spares(s, o, name, v);
    if (IS("size") || IS("leading") || IS("tracking") || IS("wrap") || IS("wrap_height") || IS("slide") || IS("rise")) if (!script_number(s, v, name, &n)) return false;
    if (IS("text")) { if (!script_text(s, v, name, &text)) return false; if (like.text && !strcmp(text, like.text)) return true; }
    else if (IS("size")) { n = fmin(4000, fmax(1, n)); if (like.size == n) return true; like.size = n; }
    else if (IS("leading")) { n = fmin(20, fmax(0, n)); if (like.leading == n) return true; like.leading = n; }
    else if (IS("tracking")) { n = fmin(1e4, fmax(-1e4, n)); if (like.tracking == n) return true; like.tracking = n; }
    else if (IS("wrap")) { n = fmin(1e5, fmax(0, n)); if (like.wide == n) return true; like.wide = n; }
    else if (IS("wrap_height")) { n = fmin(1e5, fmax(0, n)); if (like.high == n) return true; like.high = n; }
    else if (IS("slide") || IS("rise")) { double *to = IS("rise") ? &like.rise : &like.slide; n = fmin(1e5, fmax(-1e5, n)); if (*to == n) return true; *to = n; }
    else if (IS("fit")) { if (like.fill == v_true(v)) return true; like.fill = v_true(v); }
    else if (IS("valign")) { if ((k = which_of(s, v, stand_words, TEXT_STANDS, name)) < 0) return false; if ((int)like.stand == k) return true; like.stand = (TextStand)k; }
    else if (IS("flow")) { if ((k = which_of(s, v, flow_words, TEXT_FLOWS, name)) < 0) return false; if ((int)like.flow == k) return true; like.flow = (TextFlow)k; }
    else if (IS("columns")) { if ((k = which_of(s, v, column_words, 2, name)) < 0) return false; if ((int)like.rightward == k) return true; like.rightward = k; }
    else if (IS("color")) { u32 c = 0; if (!is_color(s, v, name, &c)) return false; if (like.color == c) return true; like.color = c; }
    else if (IS("align")) { if ((k = which_of(s, v, align_words, TEXT_ALIGNS, name)) < 0) return false; if ((int)like.align == k) return true; like.align = (TextAlign)k; }
    else if (IS("font") || IS("style")) {
        char where[520];
        if (!script_text(s, v, name, &t)) return false;
        if (!strcmp(IS("font") ? like.family : like.style, t)) return true;
        str_copy(IS("font") ? like.family : like.style, IS("font") ? sizeof like.family : sizeof like.style, t);
        if (!fonts_find(like.family, like.style, where, sizeof where, &like.face)) return script_fail(s, "script.no.font", t);
        Edit e = { .kind = EDIT_LAYER_ORIGIN, .canvas = o->c->id, .layer = o->l->id, .origin = origin_new(&like, text) };
        str_copy(e.path, sizeof e.path, where);
        return host_edit(s, e, true);
    }
    else return false;
    return host_edit(s, (Edit){ .kind = EDIT_LAYER_ORIGIN, .canvas = o->c->id, .layer = o->l->id, .origin = origin_new(&like, text) }, true);
}

static bool set_place(Script *s, const Spot *o, const char *name, double n)
{
    double at[4];
    int k = IS("x") ? 0 : IS("y") ? 1 : IS("width") ? 2 : 3;
    Edit e = { .kind = EDIT_LAYER_SHIFT, .canvas = o->c->id, .layer = o->l->id };
    place_of(o->l, at);
    if (!at[2] || !at[3]) return true;                  /* an empty one is nowhere */
    if (k < 2) {
        int by = (int)floor(fmin(1e7, fmax(-1e7, n - at[k])) + .5);
        if (k) e.b = by; else e.a = by;
        return !by || host_edit(s, e, true);
    }
    /* its corner stays where it is */
    n = fmin(1e5, fmax(1, n));
    if (fabs(at[k] - n) < .75) return true;
    e.kind = EDIT_LAYER_SCALE;
    e.b = 1;
    e.m[1] = e.m[2] = 1;
    e.m[k - 1] = n / at[k];
    if (!host_edit(s, e, true)) return false;           /* and what o points at is no more */
    Spot now;
    return host_find(run_project(), e.layer, &now) && set_place(s, &now, "x", at[0]) && host_find(run_project(), e.layer, &now) && set_place(s, &now, "y", at[1]);
}

static bool set_layer(Script *s, const Spot *o, const char *name, const Value *v)
{
    const Layer *l = o->l;
    Edit e = { .canvas = o->c->id, .layer = l->id };
    double n = 0;
    int k;
    if (IS("name") || IS("visible") || IS("hidden") || IS("locked") || IS("parent")) return set_node(s, o, l->id, name, v);
    if (IS("x") || IS("y") || IS("width") || IS("height")) return script_number(s, v, name, &n) && set_place(s, o, name, n);
    if (IS("references")) return set_refs(s, o, l->id, l->marks, v);
    if (IS("path") && l->origin && l->origin->kind == ORIGIN_IMAGE) { const char *t; return script_text(s, v, name, &t) && set_image(s, o, t); }
    if (IS("index")) { if (!script_number(s, v, name, &n)) return false; if (n < 0) n += o->c->layer.n; e.kind = EDIT_LAYER_ORDER; e.a = (int)fmin(1e6, fmax(0, n)); }
    else if (IS("opacity")) { if (!script_number(s, v, name, &n)) return false; e.kind = EDIT_LAYER_OPACITY; e.a = (int)floor(fmin(100, fmax(0, n)) + .5); }
    else if (IS("blend")) { if ((k = which_of(s, v, blend_ids, BLEND_COUNT, name)) < 0) return false; e.kind = EDIT_LAYER_BLEND; e.a = k; }
    else if (IS("keep_alpha")) { e.kind = EDIT_LAYER_KEEP_ALPHA; e.a = v_true(v); }
    else if (IS("mask_off")) { e.kind = EDIT_LAYER_MASK_OFF; e.a = v_true(v); }
    else if (IS("on_mask")) { e.kind = EDIT_LAYER_ON_MASK; e.a = v_true(v); }
    else if (IS("follow")) {
        if (v->kind != V_NONE && (v->kind != V_THING || v->as.thing.kind != T_LAYER)) return script_fail(s, "script.need.thing", name);
        e.kind = EDIT_LAYER_FOLLOW;
        e.a = v->kind == V_THING ? (int)v->as.thing.id : 0;
    }
    else if (l->live.of && (IS("axis") || IS("mirror") || IS("angle") || IS("scale") || IS("dx") || IS("dy"))) {
        e.kind = EDIT_LAYER_LIVE;
        e.a = 1;
        e.live = l->live;
        if (IS("axis")) {
            if (v->kind != V_NONE && (v->kind != V_THING || v->as.thing.kind != T_GUIDE)) return script_fail(s, "script.need.thing", name);
            e.live.axis = v->kind == V_THING ? v->as.thing.id : 0;
        }
        else if (IS("mirror")) e.live.flip = v_true(v);
        else if (!script_number(s, v, name, &n)) return false;
        else if (IS("angle")) e.live.angle = n;
        else if (IS("scale")) e.live.size = n;
        else if (IS("dx")) e.live.x = n;
        else e.live.y = n;
    }
    else if (origin_shape(l->origin)) return set_shape(s, o, name, v);
    else return l->origin && l->origin->kind == ORIGIN_TEXT ? set_text(s, o, name, v) : false;
    return host_edit(s, e, true);
}

/* ---- guides ---- */

static bool get_guide(Script *s, Thing t, const Spot *o, const char *name, Value *out)
{
    const Guide *g = o->g;
    if (get_node(s, o, t.id, name, g->name, g->hidden, g->locked, out)) return true;
    if (IS("x")) NUMBER(g->x);
    if (IS("y")) NUMBER(g->y);
    if (IS("kind")) WORDS(guide_words[g->shape]);
    if (IS("layer")) THING(T_LAYER, g->layer);
    if (IS("color")) { *out = g->color ? v_color(g->color) : v_none(); return true; }
    if (g->shape != GUIDE_CURVE && IS("angle")) NUMBER(g->angle);
    if (g->shape == GUIDE_LINE && IS("length")) NUMBER(g->length);
    if (g->shape == GUIDE_LINE && g->length && (IS("x2") || IS("y2"))) {
        double x, y;
        guide_key(g, o->p->aspect, KEY_END, &x, &y);
        NUMBER(name[0] == 'x' ? x : y);
    }
    if (g->shape == GUIDE_ARC && IS("radius")) NUMBER(g->radius);
    if (g->shape == GUIDE_ARC && IS("sweep")) NUMBER(g->sweep);
    if (g->shape == GUIDE_CURVE && IS("closed")) YES(g->curve->closed);
    if (g->shape == GUIDE_CURVE && IS("curve")) WORDS(curve_ids[g->curve->kind]);
    if (g->shape == GUIDE_CURVE && IS("points")) {
        *out = v_list(script_arena(s));
        for (int i = 0; i < g->curve->n; i++) {
            Value p = v_list(script_arena(s));
            v_push(&p, v_number(g->curve->pt[i][0]));
            v_push(&p, v_number(g->curve->pt[i][1]));
            v_push(out, p);
        }
        return true;
    }
    return false;
}

static bool set_guide(Script *s, const Spot *o, const char *name, const Value *v)
{
    if (IS("name") || IS("visible") || IS("hidden") || IS("locked") || IS("parent")) return set_node(s, o, o->g->id, name, v);
    Edit e = { .kind = EDIT_GUIDE_PUT, .canvas = o->c->id, .a = o->at, .guide = *o->g };
    Guide *g = &e.guide;
    double n = 0, (*pt)[3], (*own)[2];
    int k, count;
    if (IS("layer")) {
        if (v->kind != V_NONE && (v->kind != V_THING || v->as.thing.kind != T_LAYER)) return script_fail(s, "script.need.thing", name);
        return host_edit(s, (Edit){ .kind = EDIT_GUIDE_LAYER, .canvas = o->c->id, .a = o->at, .b = v->kind == V_THING ? (int)v->as.thing.id : 0 }, false);
    }
    guide_hold(g);
    bool ok = true;
    if (IS("x") || IS("y")) {
        ok = script_number(s, v, name, &n);
        double by = n - (*name == 'x' ? g->x : g->y), m[6] = { 1, 0, *name == 'x' ? by : 0, 0, 1, *name == 'y' ? by : 0 };
        if (ok && g->shape == GUIDE_CURVE) guide_move(g, m, o->p->aspect);
        else if (ok) *(*name == 'x' ? &g->x : &g->y) = n;
    }
    else if (IS("angle") && g->shape != GUIDE_CURVE) { ok = script_number(s, v, name, &n); g->angle = n; }
    else if (IS("length") && g->shape == GUIDE_LINE) {
        ok = script_number(s, v, name, &n);
        const Relation *said = relation_length(o->c, g->id);
        if (ok && said && n > 0) { guide_leave(g); return host_edit(s, (Edit){ .kind = EDIT_RELATION_VALUE, .canvas = o->c->id, .a = (int)said->id, .v = n }, false); }
        g->length = n;
    }
    else if ((IS("x2") || IS("y2")) && g->shape == GUIDE_LINE && g->length) {
        double x, y;
        ok = script_number(s, v, name, &n);
        guide_key(g, o->p->aspect, KEY_END, &x, &y);
        guide_drag_key(g, o->p->aspect, KEY_END, name[0] == 'x' ? n : x, name[0] == 'x' ? y : n);
        e.b = KEY_END;
    }
    else if (IS("radius") && g->shape == GUIDE_ARC) { ok = script_number(s, v, name, &n); g->radius = n; }
    else if (IS("sweep") && g->shape == GUIDE_ARC) { ok = script_number(s, v, name, &n); g->sweep = n; }
    else if (IS("color")) { g->color = 0; ok = v->kind == V_NONE || is_color(s, v, name, &g->color); }
    else if (g->shape == GUIDE_CURVE && (IS("points") || IS("closed") || IS("curve"))) {
        const Curve *c = o->g->curve;
        CurveKind kind = c->kind;
        bool closed = c->closed;
        own = c->pt;
        count = c->n;
        if (IS("closed")) closed = v_true(v);
        else if (IS("curve")) { k = which_of(s, v, curve_ids, CURVE_KINDS, name); ok = k >= 0; if (ok) kind = (CurveKind)k; }
        else if ((ok = points_of(s, v, 2, &pt, &count)) != false) {
            own = arena_alloc(script_arena(s), (size_t)count * sizeof *own);
            for (int i = 0; i < count; i++) { own[i][0] = pt[i][0]; own[i][1] = pt[i][1]; }
        }
        Curve *made = ok ? curve_new(kind, closed, own, count) : NULL;
        if (ok && !made) ok = script_fail(s, "script.need.points", "");
        if (made) { curve_free(g->curve); g->curve = made; g->x = own[0][0]; g->y = own[0][1]; }
    }
    else { guide_leave(g); return false; }
    if (!ok) { guide_leave(g); return false; }
    return host_edit(s, e, false);
}

/* ---- effects ---- */

static bool get_effect(Script *s, const Spot *o, const char *name, Value *out)
{
    const Fx *f = o->fx;
    const FxInfo *info = &fx_info[f->kind];
    if (IS("kind")) WORDS(info->id);
    if (IS("on")) YES(!f->off);
    if (IS("index")) NUMBER(o->at);
    if (IS("layer")) THING(T_LAYER, o->l->id);
    if (f->kind == FX_FILL && IS("color")) { *out = v_color(f->point[0].color & 0xFFFFFF); return true; }
    if (f->kind == FX_FILL && IS("stops")) {
        *out = v_list(script_arena(s));
        for (int i = 0; i < f->points; i++) {
            Value p = v_list(script_arena(s));
            v_push(&p, v_number(f->point[i].x));
            v_push(&p, v_color(f->point[i].color & 0xFFFFFF));
            v_push(&p, v_number(floor((f->point[i].color >> 24) / 2.55 + .5)));
            v_push(out, p);
        }
        return true;
    }
    if (f->kind == FX_HALO && IS("points")) {
        *out = v_list(script_arena(s));
        for (int i = 0; i < f->points; i++) {
            Value p = v_list(script_arena(s));
            v_push(&p, v_number(f->point[i].x));
            v_push(&p, v_number(f->point[i].y));
            v_push(&p, f->point[i].mix ? v_text(script_arena(s), "auto") : v_color(f->point[i].color & 0xFFFFFF));
            v_push(&p, v_number(floor((f->point[i].color >> 24) / 2.55 + .5)));
            v_push(out, p);
        }
        return true;
    }
    for (int i = 0; i < info->values; i++) {
        int n;
        if (!IS(info->value[i].id)) continue;
        const char *const *words = fx_words(f->kind, i, &n);
        if (words) WORDS(words[(int)f->v[i]]);
        if (info->value[i].lo == info->value[i].hi) YES(f->v[i] != 0);
        NUMBER(f->v[i]);
    }
    return false;
}

static bool set_effect(Script *s, const Spot *o, const char *name, const Value *v)
{
    Edit e = { .kind = EDIT_LAYER_EFFECTS, .canvas = o->c->id, .layer = o->l->id };
    Fx f = *o->fx;
    const FxInfo *info = &fx_info[f.kind];
    double n;
    int k, i = 0;
    u32 c = 0;
    if (IS("index")) {
        if (!script_number(s, v, name, &n)) return false;
        e.fx = effects_new(o->l->fx);
        k = (int)fmin(e.fx->n - 1, fmax(0, n));
        memmove(e.fx->v + o->at, e.fx->v + o->at + 1, (size_t)(e.fx->n - 1 - o->at) * sizeof f);
        memmove(e.fx->v + k + 1, e.fx->v + k, (size_t)(e.fx->n - 1 - k) * sizeof f);
        e.fx->v[k] = f;
        return host_edit(s, e, false);
    }
    if (IS("on")) f.off = !v_true(v);
    else if (f.kind == FX_FILL && IS("color")) {
        if (!is_color(s, v, name, &c)) return false;
        f.point[0].color = (f.point[0].color & 0xFF000000u) | (c & 0xFFFFFF);
    }
    else if (f.kind == FX_FILL && IS("stops")) {
        if (v->kind != V_LIST || !v->as.list->n || v->as.list->n > HALO_POINTS) return script_fail(s, "script.need.stops", "");
        f.points = 0;
        memset(f.point, 0, sizeof f.point);
        for (i = 0; i < v->as.list->n; i++) {
            const Value *p = &v->as.list->v[i];
            double x, a = 100;
            if (p->kind != V_LIST || p->as.list->n < 2) return script_fail(s, "script.need.stops", "");
            const Value *w = p->as.list->v;
            if (!script_number(s, &w[0], "at", &x) || !is_color(s, &w[1], name, &c) || (p->as.list->n > 2 && !script_number(s, &w[2], name, &a))) return false;
            f.point[f.points++] = (HaloPoint){ (float)x, 0, (c & 0xFFFFFF) | (u32)(fmin(100, fmax(0, a)) * 2.55 + .5) << 24, 0 };
        }
    }
    else if (f.kind == FX_HALO && IS("points")) {
        if (v->kind != V_LIST || v->as.list->n > HALO_POINTS) return script_fail(s, "script.need.points", "");
        f.points = 0;
        memset(f.point, 0, sizeof f.point);
        for (i = 0; i < v->as.list->n; i++) {
            const Value *p = &v->as.list->v[i];
            double x, y, a = 100;
            if (p->kind != V_LIST || p->as.list->n < 3) return script_fail(s, "script.need.points", "");
            const Value *w = p->as.list->v;
            bool mix = w[2].kind == V_TEXT && !strcmp(w[2].as.s, "auto");
            if (!script_number(s, &w[0], "x", &x) || !script_number(s, &w[1], "y", &y) || (!mix && !is_color(s, &w[2], name, &c)) || (p->as.list->n > 3 && !script_number(s, &w[3], name, &a))) return false;
            f.point[f.points++] = (HaloPoint){ (float)x, (float)y, (c & 0xFFFFFF) | (u32)(fmin(100, fmax(0, a)) * 2.55 + .5) << 24, mix };
        }
    }
    else {
        while (i < info->values && !IS(info->value[i].id)) i++;
        if (i == info->values) return false;
        int many;
        const char *const *words = fx_words(f.kind, i, &many);
        if (words) { if ((k = which_of(s, v, words, many, name)) < 0) return false; f.v[i] = (float)k; }
        else if (info->value[i].lo == info->value[i].hi) f.v[i] = v_true(v);
        else { if (!script_number(s, v, name, &n)) return false; f.v[i] = (float)n; }
    }
    fx_tidy(&f);
    e.fx = effects_new(o->l->fx);
    e.fx->v[o->at] = f;
    return host_edit(s, e, false);
}

/* ---- letters drawn by hand ---- */

static const char *const node_props[] = { "in_x", "in_y", "x", "y", "out_x", "out_y" };

static bool get_letter(Script *s, Thing t, const Spot *o, const char *name, Value *out)
{
    const Form *f = o->form;
    if (IS("name")) WORDS(f->name);
    if (IS("letter")) { char c[8]; c[utf8_put(c, f->cp)] = 0; WORDS(c); }
    if (IS("advance")) NUMBER(f->advance);
    if (IS("all")) YES(origin_usual(o->l->origin, f->cp) == f->id);
    if (IS("index")) NUMBER(o->at);
    if (IS("layer")) THING(T_LAYER, o->l->id);
    if (IS("nodes")) LIST(T_NODES);
    if (IS("path")) {
        StrBuf d = { 0 };
        form_write(f, &d);
        *out = v_text(script_arena(s), d.n ? d.s : "");
        sb_free(&d);
        return true;
    }
    return false;
}

static bool set_letter(Script *s, const Spot *o, const char *name, const Value *v)
{
    Edit e = { .kind = EDIT_LETTER_PUT, .canvas = o->c->id, .layer = o->l->id };
    const char *t;
    double n = 0;
    if (IS("all")) {
        bool on = origin_usual(o->l->origin, o->form->cp) == o->form->id;
        if (on == v_true(v)) return true;
        e.kind = EDIT_LETTER_ALL;
        e.a = (int)o->form->cp;
        e.node = on ? 0 : o->form->id;
        return host_edit(s, e, true);
    }
    if (IS("name")) {
        if (!script_text(s, v, name, &t)) return false;
        e.form = form_new(o->form);
        str_copy(e.form->name, sizeof e.form->name, t);
    } else if (IS("advance")) {
        if (!script_number(s, v, name, &n)) return false;
        e.form = form_new(o->form);
        e.form->advance = fmin(100, fmax(0, n));
    } else if (IS("path")) {
        if (!script_text(s, v, name, &t)) return false;
        StrBuf now = { 0 };                             /* the same nodes stay while it says the same */
        form_write(o->form, &now);
        bool same = !strcmp(now.n ? now.s : "", t);
        sb_free(&now);
        if (same) return true;
        e.form = form_read(t);
        if (!e.form && *t) return script_fail(s, "script.arguments", name);
        if (!e.form) e.form = form_new(NULL);
        e.form->id = o->form->id;
        e.form->cp = o->form->cp;
        e.form->advance = o->form->advance;
        str_copy(e.form->name, sizeof e.form->name, o->form->name);
    } else return false;
    return host_edit(s, e, true);
}

static bool get_form_node(Script *s, const Spot *o, const char *name, Value *out)
{
    (void)s;
    for (int i = 0; i < 6; i++) if (IS(node_props[i])) NUMBER(o->node->p[i / 2][i & 1]);
    if (IS("smooth")) YES(form_smooth(o->form, o->at));
    if (IS("index")) NUMBER(o->at);
    if (o->form == origin_drawn(o->l->origin)) { if (IS("layer")) THING(T_LAYER, o->l->id); return false; }
    if (IS("letter")) THING(T_LETTER, o->form->id);
    return false;
}

/* What pulls goes with its node; for the rest, only that number changes. */
static bool set_form_node(Script *s, const Spot *o, const char *name, const Value *v)
{
    Edit e = { .kind = EDIT_LETTER_PUT, .canvas = o->c->id, .layer = o->l->id };
    int i = 0;
    double n;
    if (IS("smooth")) {
        if (form_smooth(o->form, o->at) == v_true(v)) return true;
        e.form = form_new(o->form);
        form_set_smooth(e.form, o->at, v_true(v));
        return host_edit(s, e, true);
    }
    while (i < 6 && !IS(node_props[i])) i++;
    if (i == 6 || !script_number(s, v, name, &n)) return false;
    double at[2] = { o->node->p[i / 2][0], o->node->p[i / 2][1] };
    if (at[i & 1] == n) return true;
    at[i & 1] = n;
    e.form = form_new(o->form);
    form_drag(e.form, o->at, i / 2, at[0], at[1], true);
    return host_edit(s, e, true);
}

/* ---- relations ---- */

static bool get_relation(Script *s, const Spot *o, const char *name, Value *out)
{
    const Relation *r = o->r;
    if (IS("kind")) WORDS(relation_ids[r->kind]);
    if (IS("value")) NUMBER(r->value);
    if (IS("offset")) NUMBER(r->away);
    if (IS("from") || IS("to")) {
        const End *e = *name == 'f' ? &r->a : &r->b;
        if (e->kind == END_ORIGIN) WORDS("origin");
        if (e->kind == END_CANVAS) WORDS(spot_ids[e->part]);
        THING(e->kind == END_GUIDE ? T_GUIDE : T_LAYER, e->id);
    }
    if (IS("from_point") || IS("to_point")) {           /* none: it is tied by all of it, or by a place that has no name */
        const End *e = *name == 'f' ? &r->a : &r->b;
        if (e->kind == END_LAYER && e->part) WORDS(e->part == 1 ? "top left" : spot_ids[e->part - 1]);
        if (e->kind == END_GUIDE && e->part >= KEY_POINT) NUMBER(e->part - KEY_POINT);
        if (e->kind == END_GUIDE && e->part) WORDS(key_ids[e->part]);
        *out = v_none();
        return true;
    }
    return false;
}

/* ---- all of them ---- */

bool prop_get(Script *s, Thing t, const char *name, Value *out)
{
    Spot o;
    if (t.kind >= T_WEIGHT) return look_get(s, t, name, out);
    if (t.kind >= T_CANVASES) {
        if (!IS("length")) return false;
        const ScriptHost *h = script_host(s);
        *out = v_number(h->count(s, t));
        return !script_failed(s);
    }
    if (!host_spot(s, t, &o)) return false;
    switch (o.kind) {
    case T_PROJECT: return get_project(s, o.p, name, out);
    case T_CANVAS: return get_canvas(s, t, &o, name, out);
    case T_LAYER: return get_layer(s, t, &o, name, out);
    case T_GUIDE: return get_guide(s, t, &o, name, out);
    case T_GROUP: return get_node(s, &o, t.id, name, o.group->name, o.group->hidden, o.group->locked, out);
    case T_EFFECT: return get_effect(s, &o, name, out);
    case T_RELATION: return get_relation(s, &o, name, out);
    case T_LETTER: return get_letter(s, t, &o, name, out);
    case T_NODE: return get_form_node(s, &o, name, out);
    default: return false;
    }
}

bool prop_set(Script *s, Thing t, const char *name, const Value *v)
{
    Spot o;
    double n;
    if (t.kind >= T_CANVASES || !host_spot(s, t, &o)) return false;
    switch (o.kind) {
    case T_PROJECT: return set_project(s, o.p, name, v);
    case T_CANVAS: return set_canvas(s, &o, name, v);
    case T_LAYER: return set_layer(s, &o, name, v);
    case T_GUIDE: return set_guide(s, &o, name, v);
    case T_GROUP: return set_node(s, &o, t.id, name, v);
    case T_EFFECT: return set_effect(s, &o, name, v);
    case T_LETTER: return set_letter(s, &o, name, v);
    case T_NODE: return set_form_node(s, &o, name, v);
    case T_RELATION: if (IS("offset")) return script_number(s, v, name, &n) && host_edit(s, (Edit){ .kind = EDIT_RELATION_PLACE, .canvas = o.c->id, .a = (int)o.r->id, .v = n }, false);
        return IS("value") && script_number(s, v, name, &n) && host_edit(s, (Edit){ .kind = EDIT_RELATION_VALUE, .canvas = o.c->id, .a = (int)o.r->id, .v = n }, false);
    default: return false;
    }
}

const char *host_properties(const Project *p, u32 id)
{
    Spot o;
    static char fx[256];
    if (!host_find(p, id, &o)) return "";
    switch (o.kind) {
    case T_CANVAS: return "width height paper name";
    case T_LAYER:
        if (o.l->live.of) return "x y opacity angle scale dx dy mirror visible name blend";
        if (o.l->origin && o.l->origin->kind == ORIGIN_IMAGE) return "path x y width height opacity visible name blend";
        if (origin_shape(o.l->origin)) return "x y width height color stroke stroke_width round cap join path opacity visible name blend";
        return o.l->origin && o.l->origin->kind == ORIGIN_TEXT ? "x y text size color width height opacity leading tracking wrap wrap_height valign flow columns fit curve frame slide rise fallbacks align font style visible name blend" : "x y width height opacity visible name blend";
    case T_GUIDE: return o.g->shape == GUIDE_LINE ? o.g->length ? "x y x2 y2 length angle color visible name" : "x y angle length color visible name" : o.g->shape == GUIDE_ARC ? "x y radius angle sweep color visible name" : "x y points color visible name";
    case T_GROUP: return "visible locked name";
    case T_RELATION: return "value offset";
    case T_LETTER: return "advance path name";
    case T_NODE: return "x y in_x in_y out_x out_y";
    case T_EFFECT:
        fx[0] = 0;
        for (int i = 0; i < fx_info[o.fx->kind].values; i++) { strcat(fx, fx_info[o.fx->kind].value[i].id); strcat(fx, " "); }
        return strcat(fx, o.fx->kind == FX_HALO ? "points on" : o.fx->kind == FX_FILL ? "color stops on" : "on");
    default: return "";
    }
}
