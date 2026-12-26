#include "doc/compose.h"
#include "doc/edit.h"
#include "core/str.h"
#include "doc/blend.h"
#include "doc/dress.h"
#include "doc/ink.h"
#include "doc/live.h"
#include "doc/part.h"
#include "doc/refs.h"
#include "doc/transform.h"
#include "doc/white.h"
#include "fx/fx.h"
#include "jobs/jobs.h"
#include "media/fonts.h"
#include "media/media.h"

static void add_name(char *out, size_t cap, const char *name, const char *more)
{
    char s[160];
    snprintf(s, sizeof s, "%s%s", name, more);
    str_copy(out, cap, s);
}

static void numbered(const Canvas *c, char *out, size_t cap, const char *base)
{
    for (int n = c->layer.n + 1;; n++) {
        bool used = false;
        char s[128];
        snprintf(s, sizeof s, "%s %d", base, n);
        str_copy(out, cap, s);
        for (int i = 0; i < c->layer.n; i++) used |= !strcmp(c->layer.v[i].name, out);
        if (!used) return;
    }
}

static bool undressed;
void edit_undressed(bool on) { undressed = on; }

/* Each effect can be told from any other: those that are new, or a copy, get a number. */
static void number_effects(Layer *l, bool all)
{
    bool some = all;
    for (int i = 0; l->fx && i < l->fx->n; i++) some |= !l->fx->v[i].id;
    if (!l->fx || !some) return;
    Effects *e = effects_new(l->fx);
    for (int i = 0; i < e->n; i++) if (all || !e->v[i].id) e->v[i].id = doc_new_id();
    effects_free(l->fx);
    l->fx = e;
}

/* ---- joining layers ---- */

typedef struct { const Canvas *c; int from, to; Store *out; bool lower; } Join;

static void join_block(int i, void *ctx)
{
    const Join *j = ctx;
    int tx = j->out->x0 + i % j->out->w, ty = j->out->y0 + i / j->out->w;
    Block *b = NULL;
    for (int k = j->from; k <= j->to; k++) {
        const Layer *l = &j->c->layer.v[k];
        const Store *s = layer_seen(l);
        bool any = false;
        for (const Store *q = s; q; q = q->under) any |= store_get(q, tx, ty) != NULL;
        bool plain = j->lower && k == j->from;          /* keeps its opacity and its mode as they are */
        const Cover *m = layer_mask(l);
        if (!any || (!plain && (layer_unseen(l) || !l->opacity)) || (m && cover_none(m, tx, ty))) continue;
        if (!b && !(b = block_new())) return;
        Layer own = *l;
        if (plain) { own.hidden = own.veiled = false; own.opacity = 100; own.blend = BLEND_NORMAL; }
        compose_layer(&own, tx, ty, (const int[4]){ 0, 0, TILE, TILE }, b->px);
    }
    j->out->at[i] = b;
}

static Store *join(Canvas *c, int from, int to, bool lower)
{
    if (lower) layer_dress(c, &c->layer.v[from]);
    canvas_dress(c);
    int x0 = 0, y0 = 0, x1 = c->tw, y1 = c->th;
    for (int i = from; i <= to; i++) {
        const Store *s = layer_seen(&c->layer.v[i]);
        x0 = imin(x0, s->x0); y0 = imin(y0, s->y0);
        x1 = imax(x1, s->x0 + s->w); y1 = imax(y1, s->y0 + s->h);
    }
    Join j = { c, from, to, store_new(x0, y0, x1 - x0, y1 - y0), lower };
    jobs_for(j.out->w * j.out->h, join_block, &j);
    return j.out;
}

static void put_shown(Layer *l, Store *s) { store_free(l->shown); l->shown = s; }
static void put_store(Layer *l, Store *s) { store_free(l->store); l->store = s; put_shown(l, NULL); }      /* it will be dressed again */
static void put_effects(Layer *l, Effects *e) { effects_free(l->fx); l->fx = e; put_shown(l, NULL); }
static void put_mask(Layer *l, Cover *m) { cover_free(l->mask); l->mask = m; if (!m) l->mask_off = l->on_mask = false; }
static void put_origin(Layer *l, Origin *o) { origin_free(l->origin); l->origin = o; }
static void drop_origin(const Canvas *c, Layer *l) { l->angle = refs_angle(c, l); put_origin(l, NULL); }          /* it goes on as turned as it was */

/* What moved the layer moves also what it comes from. */
static void carry(Layer *l, const Origin *from, const Affine *a)
{
    if (!from) return;
    Origin *o = origin_new(from, NULL);
    Affine m = affine_after(a, from->m);
    memcpy(o->m, m.m, sizeof o->m);
    put_origin(l, o);
}

/* Moving it by whole pixels does not change what the effects make of it, if all of that is there. */
static void shift(const Canvas *c, Layer *l, const Layer *from, int dx, int dy)
{
    int box[4], reach = fx_reach(from->fx);
    const Store *s = from->shown;
    bool all = s && effects_same(l->fx, from->fx) && store_bounds(from->store, box)
        && box[0] - reach >= s->x0 * TILE && box[1] - reach >= s->y0 * TILE && box[2] + reach <= (s->x0 + s->w) * TILE && box[3] + reach <= (s->y0 + s->h) * TILE;
    Store *shown = all ? store_shift(s, dx, dy, c->tw, c->th) : NULL;
    if (from->mask) put_mask(l, cover_move(from->mask, (const double[9]){ 1, 0, dx, 0, 1, dy }, false, c->tw, c->th));
    put_store(l, store_shift(from->store, dx, dy, c->tw, c->th));
    put_shown(l, shown);
    carry(l, from->origin, &(Affine){ { 1, 0, dx, 0, 1, dy } });
}

/* What is selected of it goes where that says. */
static void select_again(Canvas *c, const Cover *from, const double m[static 9])
{
    bool plain = m[0] == 1 && m[4] == 1 && !m[1] && !m[3] && !affine_bends(m);
    Cover *n = NULL, *moved = cover_move(from, m, !plain, c->tw, c->th);
    if (moved) n = select_make(c, moved, &(Selection){ .kind = SELECT_SHIFT });       /* cuts it at the edges of the canvas */
    cover_free(moved);
    cover_free(c->selected);
    c->selected = n;
}

/* The canvas was turned that way: what was one of its spots is another one now. */
static void turn_spot(End *e, const double m[6])
{
    if (e->kind != END_CANVAS && e->kind != END_ORIGIN) return;
    int spot = refs_turn(e->kind == END_ORIGIN ? 0 : e->part, 0, m);
    e->kind = spot ? END_CANVAS : END_ORIGIN;
    e->part = spot;
}

/* All the canvas went there: the points of layers, and its own ones when it was turned. */
static void ties_with(Canvas *c, const double m[6], double aspect)
{
    bool turned = m[0] != 1 || m[4] != 1;
    bool side = m[0] == 0;
    for (int i = 0; i < c->relation.n; i++) {
        Relation *r = &c->relation.v[i];
        for (int q = 0; q < 2; q++) {
            End *n = q ? &r->b : &r->a;
            double x = n->x, y = n->y;
            if (turned) turn_spot(n, m);
            if (n->kind != END_LAYER) continue;
            /* the layers are there already: those that follow a turn have an angle that is the same one, or its opposite */
            if (turned && n->part) n->part = 1 + refs_turn(n->part - 1, refs_turned(refs_angle(c, &c->layer.v[canvas_find_layer(c, n->id)]), (const double[6]){ m[0], m[3], 0, m[1], m[4], 0 }), m);
            n->x = m[0] * x + m[1] * y + m[2];
            n->y = m[3] * x + m[4] * y + m[5];
        }
        if (side && r->along) r->along = r->along == ALONG_X ? ALONG_Y : ALONG_X;
    }
    for (int i = 0; i < c->layer.n; i++) {
        double *rest = c->layer.v[i].rest, x = rest[0], y = rest[1];
        rest[0] = m[0] * x + m[1] * y;
        rest[1] = m[3] * x + m[4] * y;
    }
    if (turned) relations_measure(c, aspect);
}

static void resize(Canvas *c, int w, int h, int dx, int dy, double aspect)
{
    const Affine a = { { 1, 0, dx, 0, 1, dy } };
    c->w = iclamp(w, 1, CANVAS_MOST);
    c->h = iclamp(h, 1, CANVAS_MOST);
    c->tw = (c->w + TILE - 1) / TILE;
    c->th = (c->h + TILE - 1) / TILE;
    for (int i = 0; i < c->layer.n; i++) {
        if (c->layer.v[i].live.of) live_carry(&c->layer.v[i].live, &a); else shift(c, &c->layer.v[i], &c->layer.v[i], dx, dy);
    }
    select_again(c, c->selected, (const double[9]){ 1, 0, dx, 0, 1, dy });
    for (int i = 0; i < c->guide.n; i++) guide_move(&c->guide.v[i], a.m, aspect);
    ties_with(c, a.m, aspect);
    surface_free(c->surface);
    c->surface = surface_new(c->tw * c->th);
}

static void turn_canvas(Canvas *c, Turn t, double aspect)
{
    const int box[4] = { 0, 0, c->w, c->h };
    Affine a = affine_turn(t, box);
    bool side = t == TURN_RIGHT || t == TURN_LEFT;
    if (side) {                         /* its corner is that of the canvas, not one around the same middle */
        a.m[2] = t == TURN_RIGHT ? c->h : 0;
        a.m[5] = t == TURN_RIGHT ? 0 : c->w;
        int w = c->w;
        c->w = c->h;
        c->h = w;
        c->tw = (c->w + TILE - 1) / TILE;
        c->th = (c->h + TILE - 1) / TILE;
    }
    for (int i = 0; i < c->layer.n; i++) {
        if (c->layer.v[i].live.of) { live_carry(&c->layer.v[i].live, &a); continue; }
        c->layer.v[i].angle = refs_turned(c->layer.v[i].angle, a.m);
        if (c->layer.v[i].mask) put_mask(&c->layer.v[i], cover_move(c->layer.v[i].mask, a.m, false, c->tw, c->th));
        put_store(&c->layer.v[i], ink_affine(c->layer.v[i].store, &a, false, c->tw, c->th));
        carry(&c->layer.v[i], c->layer.v[i].origin, &a);
    }
    select_again(c, c->selected, a.m);
    for (int i = 0; i < c->guide.n; i++) guide_move(&c->guide.v[i], a.m, aspect);
    ties_with(c, a.m, aspect);
    surface_free(c->surface);
    c->surface = surface_new(c->tw * c->th);
}

/* ---- canvases ---- */

static bool on_canvases(Project *p, int i, const Edit *e)
{
    const Canvas *old = p->canvas.v[i];
    switch (e->kind) {
    case EDIT_CANVAS_ADD:
        project_add(p, canvas_ref(e->made), p->active + 1);
        p->active = imin(p->active + 1, p->canvas.n - 1);
        return true;
    case EDIT_CANVAS_DELETE:
        if (p->canvas.n < 2) return false;
        canvas_free(p->canvas.v[i]);
        vec_remove(&p->canvas, i);
        if (p->active > i || p->active == p->canvas.n) p->active--;
        return true;
    case EDIT_CANVAS_COPY: {
        Canvas *n = canvas_copy(old);
        n->id = doc_new_id();
        add_name(n->name, sizeof n->name, old->name, e->text);
        surface_free(n->surface);
        n->surface = surface_new(n->tw * n->th);
        for (int k = 0; k < n->layer.n; k++) {
            n->layer.v[k].id = doc_new_id();
            Store *shown = old->layer.v[k].shown ? store_copy(old->layer.v[k].shown) : NULL;
            put_store(&n->layer.v[k], store_copy(old->layer.v[k].store));
            put_shown(&n->layer.v[k], shown);
        }
        for (int k = 0; k < n->layer.n; k++) {
            Layer *l = &n->layer.v[k];
            if (l->follow) l->follow = n->layer.v[canvas_find_layer(old, l->follow)].id;
            if (l->live.of) l->live.of = n->layer.v[canvas_find_layer(old, l->live.of)].id;
        }
        for (int k = 0; k < n->guide.n; k++) if (n->guide.v[k].layer) n->guide.v[k].layer = n->layer.v[canvas_find_layer(old, n->guide.v[k].layer)].id;
        for (int k = 0; k < n->tree.n; k++) {
            Nested *t = &n->tree.v[k];
            int l = canvas_find_layer(old, t->id), up = canvas_find_layer(old, t->up);
            if (l >= 0) t->id = n->layer.v[l].id;
            if (up >= 0) t->up = n->layer.v[up].id;
        }
        for (int k = 0; k < n->relation.n; k++) for (int q = 0; q < 2; q++) {
            End *end = q ? &n->relation.v[k].b : &n->relation.v[k].a;
            if (end->kind == END_LAYER) end->id = n->layer.v[canvas_find_layer(old, end->id)].id;
        }
        /* and all the others are other ones too */
        for (int k = 0; k < n->layer.n; k++) {
            Layer *l = &n->layer.v[k];
            number_effects(l, true);
            if (l->origin && (l->origin->forms || l->origin->rail)) put_origin(l, origin_renew(l->origin));
        }
        for (int k = 0; k < n->guide.n; k++) n->guide.v[k].id = doc_new_id();
        for (int k = 0; k < n->group.n; k++) n->group.v[k].id = doc_new_id();
        for (int k = 0; k < n->relation.n; k++) {
            n->relation.v[k].id = doc_new_id();
            for (int q = 0; q < 2; q++) { End *end = q ? &n->relation.v[k].b : &n->relation.v[k].a; if (end->kind == END_GUIDE) end->id = n->guide.v[canvas_find_guide(old, end->id)].id; }
        }
        for (int k = 0; k < n->layer.n; k++) if (n->layer.v[k].live.axis) n->layer.v[k].live.axis = n->guide.v[canvas_find_guide(old, n->layer.v[k].live.axis)].id;
        for (int k = 0; k < n->tree.n; k++) {
            Nested *t = &n->tree.v[k];
            int g = canvas_find_guide(old, t->id), of = canvas_find_group(old, t->id), up = canvas_find_group(old, t->up);
            if (t->kind == NEST_GUIDE && g >= 0) t->id = n->guide.v[g].id;
            if (t->kind == NEST_GROUP && of >= 0) t->id = n->group.v[of].id;
            if (up >= 0) t->up = n->group.v[up].id;
        }
        project_add(p, n, i + 1);
        p->active = i + 1;
        return true;
    }
    case EDIT_CANVAS_CHOOSE:
        if (p->active == i) return false;
        p->active = i;
        return true;
    case EDIT_CANVAS_ORDER: {
        int to = iclamp(e->a, 0, p->canvas.n - 1);
        if (to == i) return false;
        u32 active = p->canvas.v[p->active]->id;
        Canvas *c = p->canvas.v[i];
        vec_remove(&p->canvas, i);
        vec_insert(&p->canvas, to, c);
        p->active = project_find(p, active);
        return true;
    }
    default: return false;
    }
}

static void refit(Project *p, Canvas *c, const Canvas *was);

static bool on_canvas(Project *p, int i, const Edit *e)
{
    const Canvas *old = p->canvas.v[i];
    if (e->kind == EDIT_CANVAS_NAME) {
        if (!e->text[0] || !strcmp(old->name, e->text)) return false;
        str_copy(project_edit(p, i)->name, sizeof old->name, e->text);
        return true;
    }
    if (e->kind == EDIT_CANVAS_PAPER) {
        if (old->paper == (u32)e->a) return false;
        project_edit(p, i)->paper = (u32)e->a;
        return true;
    }
    if (e->kind == EDIT_CANVAS_TURN) {
        if (e->a < 0 || e->a >= TURN_COUNT) return false;
        turn_canvas(project_edit(p, i), (Turn)e->a, p->aspect);
        return true;
    }
    if (old->w == e->a && old->h == e->b && !e->c && !e->d) return false;
    Canvas *c = project_edit(p, i);
    resize(c, e->a, e->b, e->c, e->d, p->aspect);
    refit(p, c, old);
    return true;
}

static bool on_selection(Project *p, int i, const Edit *e, const Project *base)
{
    const Canvas *c = p->canvas.v[i];
    int b = base ? project_find(base, c->id) : -1;
    if (!e->select) return false;
    Cover *n = select_make(c, b >= 0 ? base->canvas.v[b]->selected : c->selected, e->select);
    if (!n && !c->selected) return false;
    Canvas *own = project_edit(p, i);
    cover_free(own->selected);
    own->selected = n;
    return true;
}

/* ---- layers ---- */

/* The name in the project of that file, which is added when it is not there. */
static void use_resource(Project *p, const char *path, char *name, size_t cap)
{
    int k = 0;
    while (k < p->res.n && _stricmp(p->res.v[k].path, path)) k++;
    if (k == p->res.n) { project_add_resource(p, path, NULL); p->res.v[k].by_itself = true; }
    str_copy(name, cap, p->res.v[k].name);
}

static void leave_resources(Project *p)
{
    for (int r = p->res.n - 1; r >= 0; r--) {
        bool used = !p->res.v[r].by_itself;
        for (int i = 0; i < p->canvas.n && !used; i++)
            for (int k = 0; k < p->canvas.v[i]->layer.n && !used; k++) {
                const Origin *o = p->canvas.v[i]->layer.v[k].origin;
                used = o && !strcmp(o->res, p->res.v[r].name);
                for (int q = 0; o && q < o->spares; q++) used |= !strcmp(o->spare[q].res, p->res.v[r].name);
            }
        if (!used) vec_remove(&p->res, r);
    }
}

static Layer *new_layer(Canvas *c, u32 id, const char *name)
{
    Layer n = { .id = id ? id : doc_new_id(), .opacity = 100 };
    str_copy(n.name, sizeof n.name, name);
    c->active++;
    vec_insert(&c->layer, c->active, n);
    return canvas_layer(c);
}

/* Made for another size of canvas, it has to cover this one. */
static Store *fitting(const Canvas *c, const Store *s) { return store_shift(s, 0, 0, c->tw, c->th); }

/* The other texts of its group say what this one says, each in its own way. */
static void tell_twins(Project *p, u32 twins, u32 from, const char *text)
{
    for (int i = 0; twins && i < p->canvas.n; i++)
        for (int k = 0; k < p->canvas.v[i]->layer.n; k++) {
            const Layer *o = &p->canvas.v[i]->layer.v[k];
            if (o->twins != twins || o->id == from || !o->origin || o->origin->kind != ORIGIN_TEXT) continue;
            if (!strcmp(o->origin->text ? o->origin->text : "", text)) continue;
            Canvas *c = project_edit(p, i);
            Layer *l = &c->layer.v[k];
            Origin *n = origin_saying(l->origin, text);
            Store *s = media_draw(p, n, c->tw, c->th);
            char was[64], name[64];
            if (!s) { origin_free(n); continue; }               /* its font is not here: better the old text than none */
            origin_name(l->origin, was, sizeof was);
            origin_name(n, name, sizeof name);
            if (!strcmp(l->name, was)) str_copy(l->name, sizeof l->name, name);
            put_store(l, s);
            put_origin(l, n);
        }
}

static bool on_twin(Project *p, int i, const Edit *e)
{
    int k = e->layer ? canvas_find_layer(p->canvas.v[i], e->layer) : p->canvas.v[i]->active, oi = -1, ok = -1;
    if (k < 0) return false;
    const Layer *l = &p->canvas.v[i]->layer.v[k];
    if (!e->a) {
        if (!l->twins) return false;
        project_edit(p, i)->layer.v[k].twins = 0;
        return true;
    }
    for (int q = 0; q < p->canvas.n && ok < 0; q++) if ((ok = canvas_find_layer(p->canvas.v[q], (u32)e->a)) >= 0) oi = q;
    if (ok < 0 || (oi == i && ok == k)) return false;
    const Layer *o = &p->canvas.v[oi]->layer.v[ok];
    if (!l->origin || !o->origin || l->origin->kind != ORIGIN_TEXT || o->origin->kind != ORIGIN_TEXT || (o->twins && o->twins == l->twins)) return false;
    u32 group = o->twins ? o->twins : doc_new_id(), other = o->id;
    project_edit(p, oi)->layer.v[ok].twins = group;
    project_edit(p, i)->layer.v[k].twins = group;
    const Origin *says = p->canvas.v[oi]->layer.v[ok].origin;
    char *text = mem_strdup(says->text ? says->text : "");
    tell_twins(p, group, other, text);
    mem_free(text);
    return true;
}

/* Those of the layer, that may be newer than what the interface knew. */
static Origin *with_touches(const Origin *o, const Origin *old)
{
    if (o->kind != ORIGIN_TEXT || !old || old->kind != ORIGIN_TEXT) return origin_new(o, NULL);
    Origin like = *o;
    Origin *now = origin_saying(old, o->text ? o->text : "");
    like.touch = now->touch;
    like.touches = now->touches;
    like.form = now->form;
    like.forms = now->forms;
    like.pick = now->pick;
    like.picks = now->picks;
    Origin *n = origin_new(&like, NULL);
    origin_free(now);
    return n;
}

static bool on_origin(Project *p, int i, const Edit *e, const char **refused)
{
    int k = canvas_find_layer(p->canvas.v[i], e->layer);
    char was[64] = "", name[64];
    if (e->kind == EDIT_LAYER_RASTER) {
        Canvas *c = project_edit(p, i);
        new_layer(c, 0, e->text)->store = fitting(c, e->store);
        return true;
    }
    if (!e->origin) return false;
    if (k >= 0 && p->canvas.v[i]->layer.v[k].locked) { *refused = "layer.is.locked"; return false; }
    Canvas *c = project_edit(p, i);
    if (e->path[0]) use_resource(p, e->path, e->origin->res, sizeof e->origin->res);
    for (int q = 0; q < e->origin->spares; q++) {           /* those that come by their name */
        Spare *s = &e->origin->spare[q];
        char where[520];
        if (!s->res[0] && fonts_find(s->family, s->style, where, sizeof where, &s->face)) use_resource(p, where, s->res, sizeof s->res);
    }
    Origin *made = e->a || k < 0 ? origin_ref(e->origin) : with_touches(e->origin, c->layer.v[k].origin);
    Store *s = e->store ? fitting(c, e->store) : media_draw(p, made, c->tw, c->th);
    if (!s) s = store_new(0, 0, c->tw, c->th);
    origin_name(e->origin, name, sizeof name);
    Layer *l = k < 0 ? new_layer(c, e->layer, name) : &c->layer.v[k];
    if (l->origin) origin_name(l->origin, was, sizeof was);
    if (!strcmp(l->name, was)) str_copy(l->name, sizeof l->name, name);     /* nobody gave it another */
    l->live.of = 0;
    put_store(l, s);
    put_origin(l, made);
    if (e->origin->kind == ORIGIN_TEXT) tell_twins(p, l->twins, l->id, e->origin->text ? e->origin->text : "");
    return true;
}

static bool on_letter(Project *p, int i, const Edit *e, const char **refused)
{
    const Canvas *was = p->canvas.v[i];
    int k = e->layer ? canvas_find_layer(was, e->layer) : was->active;
    const Origin *o = k < 0 ? NULL : was->layer.v[k].origin;
    if (!o || !(o->kind == ORIGIN_TEXT || (origin_shape(o) && e->kind == EDIT_LETTER_PUT))) return false;       /* the drawing of a layer is changed as a letter is */
    if (was->layer.v[k].locked) { *refused = "layer.is.locked"; return false; }
    const bool rail = e->kind == EDIT_LETTER_PUT && e->form && o->place && o->rail && o->rail->id == e->form->id;      /* where a text goes */
    u32 cp = (u32)e->a, goes = e->node;
    const Form *like = origin_variant(o, e->kind == EDIT_LETTER_NEW ? e->up : e->kind == EDIT_LETTER_PUT && e->form ? e->form->id : e->node);
    if (rail) like = o->rail;
    Origin *now = NULL;
    if (e->kind != EDIT_LETTER_NEW && !like && (e->kind == EDIT_LETTER_PUT || e->kind == EDIT_LETTER_DELETE || e->node)) return false;
    if (like && e->kind == EDIT_LETTER_ALL && like->cp != cp) return false;
    switch (e->kind) {
    case EDIT_LETTER_NEW: {
        Form *f = like ? form_new(like) : letters_form(p, o, cp);
        if (!f) return false;
        form_renew(f);
        if (e->node) f->id = e->node;
        goes = f->id;
        f->cp = cp;
        char letter[8];
        letter[utf8_put(letter, cp)] = 0;
        str_copy(f->name, sizeof f->name, letter);
        for (int n = 2, q = 0; q < o->forms; q++)               /* O, O 2, O 3... */
            if (!strcmp(o->form[q].f->name, f->name)) { snprintf(f->name, sizeof f->name, "%s %d", letter, n++); q = -1; }
        now = origin_with(o, f, e->b == 2 ? !origin_usual(o, cp) : e->b);
        form_free(f);
        break;
    }
    case EDIT_LETTER_PUT:
        if (form_same(like, e->form) && !strcmp(like->name, e->form->name)) return false;
        now = rail ? origin_railed(o, o->place, e->form) : origin_with(o, e->form, origin_usual(o, like->cp) == like->id);
        break;
    case EDIT_LETTER_DELETE: now = origin_without(o, e->node); break;
    case EDIT_LETTER_ALL: now = origin_all(o, cp, e->node); break;
    default: now = origin_new(o, NULL); break;
    }
    for (int q = 0; q < e->nids && (e->kind == EDIT_LETTER_PICK || e->kind == EDIT_LETTER_NEW); q++) {
        Origin *n = origin_pick(now, (int)e->ids[q], goes);
        origin_free(now);
        now = n;
    }
    Canvas *c = project_edit(p, i);
    Layer *l = &c->layer.v[k];
    Store *s = media_draw(p, now, c->tw, c->th);
    if (s) put_store(l, s);             /* without its font it is seen as it was */
    put_origin(l, now);
    return true;
}

/* Only what is selected of it goes there, and the selection with it. */
static void transform_part(Canvas *c, Layer *l, const Canvas *was, const Layer *from, const Edit *e, const Affine *a)
{
    if (e->kind == EDIT_LAYER_SHIFT && !e->a && !e->b) put_store(l, store_copy(from->store));
    else {
        Store *part = part_take(from->store, was->selected, false), *rest = part_take(from->store, was->selected, true);
        Store *moved = e->kind == EDIT_LAYER_SHIFT ? store_shift(part, e->a, e->b, c->tw, c->th) : store_affine(part, a, e->kind == EDIT_LAYER_SCALE && e->b, c->tw, c->th);
        put_store(l, part_join(rest, moved, c->tw, c->th));
        store_free(part);
        store_free(rest);
        store_free(moved);
    }
    select_again(c, was->selected, a->m);
}

/* ---- moving, with what is tied to it ---- */

typedef enum { GO_NOWHERE, GO_MOVE, GO_TURN, GO_FREE } Go;      /* by whole pixels, by quarters or in a mirror, or in any way */
typedef struct { Affine a; Go how; bool smooth; } Way;

static Way way_after(const Way *w, const double m[static 9], bool turns)
{
    Way n = *w;
    if (w->how == GO_NOWHERE) memcpy(n.a.m, m, sizeof n.a.m);
    else { Affine then; memcpy(then.m, m, sizeof then.m); n.a = affine_after(&then, w->a.m); }
    if (turns) { n.how = GO_FREE; n.smooth = true; }
    else if (n.how == GO_NOWHERE) n.how = GO_MOVE;
    return n;
}

/* One layer goes there, from how it is or how it was in `from`. */
static void go(Project *p, Canvas *c, Layer *l, const Layer *from, const Way *w)
{
    Affine a = w->a;
    double *rest = l->rest;
    if (w->how != GO_FREE) {            /* what does not fit in whole pixels is kept for the next time */
        for (int k = 0; k < 2; k++) {
            double to = a.m[k * 3 + 2] + (w->how == GO_MOVE ? from->rest[k] : 0);
            a.m[k * 3 + 2] = floor(to + .5);
            rest[k] = fabs(to - a.m[k * 3 + 2]) < 1e-6 ? 0 : to - a.m[k * 3 + 2];
        }
    } else rest[0] = rest[1] = 0;
    if (w->how == GO_MOVE) { shift(c, l, from, (int)fmax(-1e8, fmin(1e8, a.m[2])), (int)fmax(-1e8, fmin(1e8, a.m[5]))); return; }
    bool free_ = w->how == GO_FREE, had = from->origin != NULL;
    int box[4] = { 0 };
    if (affine_bends(a.m)) store_bounds(from->store, box);
    l->angle = refs_turned(refs_angle(c, from), affine_near(a.m, (box[0] + box[2]) / 2., (box[1] + box[3]) / 2.).m);
    if (from->mask) put_mask(l, cover_move(from->mask, a.m, free_ && w->smooth, c->tw, c->th));
    const Store *store = from->store;
    if (!free_) {
        put_store(l, ink_affine(store, &a, false, c->tw, c->th));
        carry(l, from->origin, &a);
        return;
    }
    carry(l, from->origin, &a);
    Store *again = had ? media_draw(p, l->origin, c->tw, c->th) : NULL;
    if (!again) put_origin(l, NULL);                    /* what it came from is gone: these pixels are all there is */
    put_store(l, again ? again : ink_affine(store, &a, w->smooth, c->tw, c->th));
}

/* What the gesture did before to where things are is as if it had not been. */
static void rewind_to(Canvas *c, const Canvas *from)
{
    if (!from) return;
    for (int i = 0; i < c->guide.n; i++) {
        int k = canvas_find_guide(from, c->guide.v[i].id);
        if (k < 0) continue;
        guide_hold(&from->guide.v[k]);
        guide_leave(&c->guide.v[i]);
        c->guide.v[i] = from->guide.v[k];
    }
    for (int i = 0; i < c->relation.n; i++) for (int k = 0; k < from->relation.n; k++)
        if (from->relation.v[k].id == c->relation.v[i].id) c->relation.v[i] = from->relation.v[k];
    for (int i = 0; i < c->layer.n; i++) {
        Layer *l = &c->layer.v[i], n = *l;
        int k = canvas_find_layer(from, l->id);
        if (k < 0 || from->layer.v[k].store == l->store) continue;
        const Layer *o = &from->layer.v[k];
        n.store = o->store;
        n.shown = o->shown;
        n.origin = o->origin;
        n.mask = o->mask;
        n.live = o->live;
        n.made.store = o->made.store;
        n.made.mask = o->made.mask;
        memcpy(n.made.m, o->made.m, sizeof n.made.m);
        memcpy(n.rest, o->rest, sizeof n.rest);
        n.angle = o->angle;
        layer_hold(&n);
        layer_leave(l);
        *l = n;
    }
}

static volatile LONG blamed[BLAMED_MOST], blames, blamed_when;

int edit_blamed(u32 id[BLAMED_MOST], u32 *when)
{
    int n = iclamp((int)blames, 0, BLAMED_MOST);
    for (int i = 0; i < n; i++) id[i] = (u32)blamed[i];
    *when = (u32)blamed_when;
    return n;
}

static bool cannot(Canvas *c, const Canvas *was, double aspect, u32 id, const char **refused)
{
    u32 v[BLAMED_MOST];
    int n = relations_against(c, was, aspect, id, v, BLAMED_MOST);
    for (int i = 0; i < n; i++) blamed[i] = (LONG)v[i];
    InterlockedExchange(&blames, n);
    InterlockedIncrement(&blamed_when);
    *refused = "relation.against";
    return false;
}

/* Everything tied to what changed takes its place. way: where each layer goes already, or NULL. id: the
   relation that is new, or 0. False when that cannot be, and then the canvas is not good for anything. */
static bool settle_at(Project *p, Canvas *c, const Canvas *was, End held, const End *pin, u32 id, Way *way, const char **refused)
{
    LayerMoves moves = { 0 };
    Way *own = way ? way : mem_alloc((size_t)c->layer.n * sizeof *own);
    bool good = !c->relation.n || relations_solve(c, was, p->aspect, &held, held.kind != END_ORIGIN, pin, &moves);
    if (pin && !c->relation.n) good = relations_solve(c, was, p->aspect, &held, 0, pin, &moves);
    if (!good && refused) cannot(c, was, p->aspect, id, refused);
    for (int i = 0; i < moves.n; i++)
        for (int k = 0; k < c->layer.n; k++) if (relation_root(c, c->layer.v[k].id) == moves.v[i].layer) own[k] = way_after(&own[k], moves.v[i].m, moves.v[i].turns);
    for (int k = 0; good && k < c->relation.n; k++) for (int q = 0; q < 2; q++) {              /* the same corner has another name once it is turned */
        End *e = q ? &c->relation.v[k].b : &c->relation.v[k].a;
        int l = e->kind == END_LAYER && e->part ? canvas_find_layer(c, e->id) : -1;
        if (l >= 0 && own[l].how > GO_MOVE) e->part = 1 + refs_turn(e->part - 1, refs_angle(c, &c->layer.v[l]), own[l].a.m);
    }
    for (int k = 0; good && k < c->layer.n; k++) {
        Layer *l = &c->layer.v[k];
        if (own[k].how == GO_NOWHERE || l->live.of) continue;
        const Layer from = *l;
        layer_hold(&from);
        go(p, c, l, &from, &own[k]);
        Layer done = from;
        layer_leave(&done);
    }
    for (int k = 0; good && k < c->layer.n; k++) {
        Live *v = &c->layer.v[k].live;
        if (own[k].how == GO_NOWHERE || !v->of) continue;
        int of = canvas_find_layer(c, v->of);
        if (of >= 0 && own[of].how != GO_NOWHERE) live_carry(v, &own[k].a);
        else { Affine a = affine_after(&own[k].a, v->m); live_set(v, a.m); }
    }
    vec_free(&moves);
    if (!way) mem_free(own);
    return good;
}

static bool settle(Project *p, Canvas *c, const Canvas *was, End held, u32 id, Way *way, const char **refused) { return settle_at(p, c, was, held, NULL, id, way, refused); }

/* What is measured from its corners and its sides goes with them, and when that cannot be it is measured again. */
static void refit(Project *p, Canvas *c, const Canvas *was)
{
    if (c->relation.n && !settle(p, c, was, (End){ .kind = END_ORIGIN }, 0, NULL, NULL)) relations_measure(c, p->aspect);
}

static bool sized(const Canvas *c, u32 layer)
{
    for (int i = 0; i < c->relation.n; i++) if (relation_sizes(&c->relation.v[i]) && c->relation.v[i].a.id == layer) return true;
    return false;
}

/* The references of layers are where what is painted is now, and what is tied to them goes with them. */
static bool follow_refs(Project *p, int i, bool *moved)
{
    const Canvas *old = p->canvas.v[i];
    Canvas *c = NULL, *was = NULL;
    End held = { .kind = END_ORIGIN };
    *moved = false;
    for (int k = 0; k < old->relation.n; k++) for (int q = 0; q < 2; q++) {
        End e = q ? old->relation.v[k].b : old->relation.v[k].a;
        RefFrame f;
        int l = e.kind == END_LAYER && e.part ? canvas_find_layer(old, e.id) : -1;
        if (l < 0 || !refs_layer(old, &old->layer.v[l], &f)) continue;
        const double x = e.x, y = e.y, angle = e.angle;
        refs_place(&f, p->aspect, e.part - 1, &e.x, &e.y, &e.angle);
        /* the pixels of one that is as big as somebody said end where a whole one does */
        if (sized(old, e.id) && fabs(e.x - x) < 2 && fabs(e.y - y) < 2 && fabs(remainder(e.angle - angle, 180)) < .5) continue;
        if (fabs(e.x - x) < 1e-5 && fabs(e.y - y) < 1e-5 && (e.part <= SPOT_LEFT || fabs(remainder(e.angle - angle, 180)) < 1e-7)) continue;
        if (!c) { was = canvas_ref(p->canvas.v[i]); c = project_edit(p, i); old = was; held = e; }
        if (q) c->relation.v[k].b = e; else c->relation.v[k].a = e;
    }
    if (!c) return false;
    if (!settle(p, c, was, held, 0, NULL, NULL)) relations_measure(c, p->aspect);
    for (int k = 0; k < c->layer.n; k++) *moved |= c->layer.v[k].store != was->layer.v[k].store || memcmp(c->layer.v[k].live.m, was->layer.v[k].live.m, sizeof was->layer.v[k].live.m);
    canvas_free(was);
    return true;
}

/* What is worked out from the rest of the canvas. */
static void work_out(Project *p, int i)
{
    live_place(p->canvas.v[i], p->aspect);
    if (undressed) live_make(p->canvas.v[i]); else canvas_dress(p->canvas.v[i]);
}

bool edit_refit(Project *p, int i, bool *moved)
{
    if (!follow_refs(p, i, moved)) return false;
    work_out(p, i);
    return true;
}

/* That layer goes there, and with it those that follow it and what is tied to them. */
static bool move_layer(Project *p, Canvas *c, const Canvas *was, int k, Way w, const char **refused)
{
    int n = c->layer.n;
    u32 id = c->layer.v[k].id, root = relation_root(c, id);
    Way *way = mem_alloc((size_t)n * sizeof *way);
    bool *which = mem_alloc((size_t)n);
    for (int q = 0; q < n; q++) {
        which[q] = q == k || (canvas_follows(c, c->layer.v[q].id, id) && relation_root(c, c->layer.v[q].id) == root);
        if (which[q]) way[q] = w;
    }
    int box[4] = { 0 };
    if (affine_bends(w.a.m)) store_bounds(was->layer.v[k].store, box);
    relations_carry(c, which, affine_near(w.a.m, (box[0] + box[2]) / 2., (box[1] + box[3]) / 2.).m, p->aspect);
    bool good = settle(p, c, was, (End){ .kind = END_LAYER, .id = id }, 0, way, refused);
    mem_free(way);
    mem_free(which);
    return good;
}

/* ---- those that show another ---- */

/* What is done on it is done on the other one. */
static bool elsewhere(EditKind k)
{
    return k == EDIT_LAYER_CLEAR || k == EDIT_LAYER_EFFECTS || k == EDIT_LAYER_BAKE || k == EDIT_LAYER_WHITE || k == EDIT_LAYER_MASK || k == EDIT_LAYER_MASK_BAKE
        || k == EDIT_LAYER_MASK_OFF || k == EDIT_LAYER_ON_MASK || k == EDIT_LAYER_KEEP_ALPHA || k == EDIT_LAYER_UNTOUCH;
}

static bool new_live(Canvas *c, int k, const Edit *e)
{
    const Layer *l = &c->layer.v[k];
    int box[4];
    if (!store_bounds(l->store, box)) { box[0] = box[1] = 0; box[2] = c->w; box[3] = c->h; }
    Live v = e->live;
    v.of = l->id;
    v.axis = v.axis && canvas_find_guide(c, v.axis) >= 0 ? v.axis : 0;
    v.px = (box[0] + box[2]) / 2.0;
    v.py = (box[1] + box[3]) / 2.0;
    if (e->b) v.x += box[2] - box[0];
    if (!(v.size > 0)) v.size = 1;
    if (l->live.of) {                   /* of the same one, after what this one does */
        Canvas one = { 0 };
        Layer both[2] = { { .id = 1 }, { .live = v } };
        both[1].live.of = 1;
        both[1].live.axis = 0;
        one.layer.v = both;
        one.layer.n = 2;
        live_place(&one, 1);
        Affine a;
        memcpy(a.m, both[1].live.m, sizeof a.m);
        a = affine_after(&a, l->live.m);
        v = l->live;
        live_set(&v, a.m);
    }
    Layer n = { .id = doc_new_id(), .opacity = l->opacity, .blend = l->blend, .store = store_new(0, 0, c->tw, c->th), .live = v };
    add_name(n.name, sizeof n.name, l->name, e->text);
    vec_insert(&c->layer, k + 1, n);
    c->active = k + 1;
    return true;
}
static bool on_layers(Project *p, int i, const Edit *e, const Project *base, const char **refused)
{
    const Canvas *old = p->canvas.v[i];
    int k = e->layer ? canvas_find_layer(old, e->layer) : old->active;
    if (k < 0) return false;
    const Layer *was = &old->layer.v[k];
    if (was->live.of && elsewhere(e->kind)) {
        Edit there = *e;
        Affine back = live_back(&was->live);
        there.layer = was->live.of;
        if (e->kind == EDIT_LAYER_WHITE) {
            there.a = (int)floor(back.m[0] * e->a + back.m[1] * e->b + back.m[2] + .5);
            there.b = (int)floor(back.m[3] * e->a + back.m[4] * e->b + back.m[5] + .5);
        }
        if (!old->selected) return on_layers(p, i, &there, base, refused);
        /* what is selected here is another place there */
        Canvas *own = canvas_ref(project_edit(p, i));
        Cover *here = own->selected;
        own->selected = cover_move(here, back.m, true, own->tw, own->th);
        bool did = on_layers(p, i, &there, base, refused);
        canvas_free(own);
        own = p->canvas.v[i];
        cover_free(own->selected);
        own->selected = here;
        return did;
    }    bool touches = e->kind == EDIT_LAYER_DELETE || e->kind == EDIT_LAYER_CLEAR || e->kind == EDIT_LAYER_SHIFT || e->kind == EDIT_LAYER_MERGE
                || e->kind == EDIT_LAYER_TURN || e->kind == EDIT_LAYER_SCALE || e->kind == EDIT_LAYER_RASTER || e->kind == EDIT_LAYER_MASK || e->kind == EDIT_LAYER_MASK_BAKE;
    bool part = old->selected && !was->origin, moves = e->kind == EDIT_LAYER_SHIFT || e->kind == EDIT_LAYER_TURN || e->kind == EDIT_LAYER_SCALE;
    int box[4];
    if (was->live.of && was->live.axis && moves) { *refused = "live.on.guide"; return false; }
    if (was->live.of && e->kind == EDIT_LAYER_FOLLOW && e->a) { *refused = "live.goes"; return false; }
    if (was->live.of && e->kind == EDIT_LAYER_SCALE && e->c) { *refused = "live.shape"; return false; }
    if (was->follow && moves) { *refused = "layer.follows"; return false; }
    if (touches && (layer_still(was) || (e->kind == EDIT_LAYER_MERGE && k > 0 && layer_still(&old->layer.v[k - 1])))) { *refused = "layer.is.locked"; return false; }
    /* first what would change nothing */
    switch (e->kind) {
    case EDIT_LAYER_DELETE: case EDIT_LAYER_FLATTEN: if (old->layer.n < 2) return false; break;
    case EDIT_LAYER_MERGE: if (!k) return false; break;
    case EDIT_LAYER_CHOOSE: if (k == old->active) return false; break;
    case EDIT_LAYER_NAME: if (!e->text[0] || !strcmp(was->name, e->text)) return false; break;
    case EDIT_LAYER_ORDER: if (iclamp(e->a, 0, old->layer.n - 1) == k) return false; break;
    case EDIT_LAYER_OPACITY: if (was->opacity == iclamp(e->a, 0, 100)) return false; break;
    case EDIT_LAYER_BLEND: if (was->blend == (Blend)e->a || e->a < 0 || e->a >= BLEND_COUNT) return false; break;
    case EDIT_LAYER_HIDDEN: if (was->hidden == !!e->a) return false; break;
    case EDIT_LAYER_LOCKED: if (was->locked == !!e->a) return false; break;
    case EDIT_LAYER_KEEP_ALPHA: if (was->keep_alpha == !!e->a) return false; break;
    case EDIT_LAYER_RASTER: if (!was->origin && !was->live.of) return false; break;
    case EDIT_LAYER_LIVE:
        if (!isfinite(e->live.x + e->live.y + e->live.angle + e->live.size)) return false;
        if (e->a && !was->live.of) return false;
        break;
    case EDIT_LAYER_UNTOUCH: if (!was->origin || !was->origin->touches) return false; break;
    case EDIT_LAYER_CLEAR:
        if (!store_bytes(was->store)) return false;
        if (old->selected && was->origin) { *refused = was->origin->kind == ORIGIN_TEXT ? "layer.is.text" : was->origin->kind == ORIGIN_SHAPE ? "layer.is.shape" : "layer.is.image"; return false; }
        break;
    case EDIT_LAYER_MASK: if (e->a < 0 || e->a > 3 || (!was->mask && (!e->a || e->a == 3))) return false; break;
    case EDIT_LAYER_MASK_BAKE: if (!was->mask) return false; break;
    case EDIT_LAYER_MASK_OFF: if (!was->mask || was->mask_off == !!e->a) return false; break;
    case EDIT_LAYER_ON_MASK: if (!was->mask || was->on_mask == !!e->a) return false; break;
    case EDIT_LAYER_SHIFT: if (!base && !e->a && !e->b) return false; break;
    case EDIT_LAYER_TURN: if (e->a < 0 || e->a >= TURN_COUNT || !store_bounds(was->store, box)) return false; break;
    case EDIT_LAYER_EFFECTS: if (effects_same(was->fx, e->fx)) return false; break;
    case EDIT_LAYER_BAKE: if (!was->fx) return false; break;
    case EDIT_LAYER_FOLLOW:
        if (was->follow == (u32)e->a) return false;
        if (e->a && ((u32)e->a == was->id || canvas_find_layer(old, (u32)e->a) < 0)) return false;
        if (e->a && canvas_follows(old, (u32)e->a, was->id)) { *refused = "layer.follow.circle"; return false; }
        break;
    default: break;
    }
    Canvas *c = project_edit(p, i);
    Layer *l = &c->layer.v[k];
    switch (e->kind) {
    case EDIT_LAYER_ADD: {
        Layer n = { .id = doc_new_id(), .store = store_new(0, 0, c->tw, c->th), .opacity = 100 };
        numbered(c, n.name, sizeof n.name, e->text);
        vec_insert(&c->layer, k + 1, n);
        c->active = k + 1;
        break;
    }
    case EDIT_LAYER_COPY: {
        Layer n = *l;
        n.id = doc_new_id();
        layer_hold(&n);
        put_store(&n, store_copy(l->store));
        if (part) {
            put_store(&n, part_take(l->store, c->selected, false));
            put_mask(&n, NULL);
        } else if (l->shown) put_shown(&n, store_copy(l->shown));
        if (part) n.live.of = 0;
        n.locked = false;
        number_effects(&n, true);
        if (n.origin && (n.origin->forms || n.origin->rail)) put_origin(&n, origin_renew(n.origin));
        add_name(n.name, sizeof n.name, l->name, e->text);
        vec_insert(&c->layer, k + 1, n);
        c->active = k + 1;
        break;
    }
    case EDIT_LAYER_DELETE: canvas_remove_layer(c, k); break;
    case EDIT_LAYER_CHOOSE: c->active = k; break;
    case EDIT_LAYER_NAME: str_copy(l->name, sizeof l->name, e->text); break;
    case EDIT_LAYER_ORDER: {
        int to = iclamp(e->a, 0, c->layer.n - 1);
        return nest_beside(c, l->id, c->layer.v[to].id, to > k);
    }
    case EDIT_LAYER_OPACITY: l->opacity = iclamp(e->a, 0, 100); break;
    case EDIT_LAYER_BLEND: l->blend = (Blend)e->a; break;
    case EDIT_LAYER_HIDDEN: l->hidden = e->a != 0; break;
    case EDIT_LAYER_LOCKED: l->locked = e->a != 0; break;
    case EDIT_LAYER_KEEP_ALPHA: l->keep_alpha = e->a != 0; break;
    case EDIT_LAYER_MERGE:
        put_store(&c->layer.v[k - 1], join(c, k - 1, k, true));
        drop_origin(c, &c->layer.v[k - 1]);
        c->layer.v[k - 1].live.of = 0;
        put_effects(&c->layer.v[k - 1], NULL);
        put_mask(&c->layer.v[k - 1], NULL);
        for (int q = 0; q < c->layer.n; q++) if (q != k - 1 && c->layer.v[q].follow == c->layer.v[k].id) c->layer.v[q].follow = c->layer.v[k - 1].id;
        for (int q = 0; q < c->guide.n; q++) if (c->guide.v[q].layer == c->layer.v[k].id) c->guide.v[q].layer = c->layer.v[k - 1].id;
        for (int q = c->relation.n - 1; q >= 0; q--) {
            Relation *r = &c->relation.v[q];
            if (r->a.kind == END_LAYER && r->a.id == c->layer.v[k].id) r->a.id = c->layer.v[k - 1].id;
            if (r->b.kind == END_LAYER && r->b.id == c->layer.v[k].id) r->b.id = c->layer.v[k - 1].id;
            if (r->a.kind == r->b.kind && r->a.id == r->b.id) vec_remove(&c->relation, q);
        }
        canvas_remove_layer(c, k);
        c->active = k - 1;
        break;
    case EDIT_LAYER_FLATTEN: {
        Layer n = { .id = doc_new_id(), .store = join(c, 0, c->layer.n - 1, false), .opacity = 100 };
        str_copy(n.name, sizeof n.name, c->layer.v[0].name);
        while (c->layer.n) canvas_remove_layer(c, c->layer.n - 1);
        vec_push(&c->layer, n);
        c->active = 0;
        break;
    }
    case EDIT_LAYER_CLEAR:
        put_store(l, c->selected ? part_take(l->store, c->selected, true) : store_new(0, 0, c->tw, c->th));
        if (c->selected) drop_origin(c, l); else { put_origin(l, NULL); l->angle = 0; }
        break;
    case EDIT_LAYER_MASK: {
        Cover *m = NULL;
        if (e->a == 3) m = cover_not(l->mask);
        else if (e->a) {
            m = c->selected ? cover_ref(c->selected) : cover_new(0, 0, c->tw, c->th, true);
            if (e->a == 2) { Cover *no = cover_not(m); cover_free(m); m = no; }
        }
        put_mask(l, m);
        l->on_mask = m != NULL;
        l->mask_off = false;
        break;
    }
    case EDIT_LAYER_MASK_BAKE: put_store(l, part_take(l->store, l->mask, false)); put_mask(l, NULL); drop_origin(c, l); break;
    case EDIT_LAYER_MASK_OFF: l->mask_off = e->a != 0; break;
    case EDIT_LAYER_ON_MASK: l->on_mask = e->a != 0; break;
    case EDIT_LAYER_RASTER: {
        int of = l->live.of ? canvas_find_layer(c, l->live.of) : -1;
        if (of >= 0 && !c->layer.v[of].origin && c->layer.v[of].store->ink) {      /* it knows how it was painted, as the one it showed */
            Store *own = store_copy(l->store);
            ink_free(own->ink);
            own->ink = ink_move(ink_ref(c->layer.v[of].store->ink), l->live.m);
            put_store(l, own);
        }
        drop_origin(c, l);
        l->live.of = 0;
        break;
    }
    case EDIT_LAYER_LIVE:
        if (!e->a) return new_live(c, k, e);
        l->live.axis = e->live.axis && canvas_find_guide(c, e->live.axis) >= 0 ? e->live.axis : 0;
        l->live.flip = e->live.flip;
        l->live.angle = remainder(e->live.angle, 360);
        l->live.size = fmin(100, fmax(.01, e->live.size));
        l->live.x = e->live.x;
        l->live.y = e->live.y;
        break;
    case EDIT_LAYER_UNTOUCH: {
        Origin like = *l->origin;
        like.touch = NULL;
        like.touches = 0;
        Origin *plain = origin_new(&like, NULL);
        Store *s = media_draw(p, plain, c->tw, c->th);
        if (s) put_store(l, s);
        put_origin(l, plain);
        break;
    }
    case EDIT_LAYER_EFFECTS: put_effects(l, effects_ref(e->fx)); break;
    case EDIT_LAYER_BAKE:
        layer_dress(c, l);
        if (l->shown) { put_store(l, store_flat(l->shown)); drop_origin(c, l); }
        put_effects(l, NULL);
        break;
    case EDIT_LAYER_WHITE: put_effects(l, white_effects(c, l, e->a, e->b, e->c)); break;
    case EDIT_LAYER_FOLLOW: l->follow = (u32)e->a; break;
    case EDIT_LAYER_TURN: case EDIT_LAYER_SHIFT: case EDIT_LAYER_SCALE: {
        Affine a = { { 1, 0, 0, 0, 1, 0 } };
        int bi = base ? project_find(base, c->id) : -1, bk = bi < 0 ? -1 : canvas_find_layer(base->canvas.v[bi], l->id);
        const Canvas *from = bk >= 0 ? base->canvas.v[bi] : c;
        const Layer *whole = bk >= 0 ? &from->layer.v[bk] : l;
        part = from->selected && !whole->origin && !whole->live.of;
        if (e->kind != EDIT_LAYER_SHIFT) {
            Store *only = part ? part_take(whole->store, from->selected, false) : NULL;
            bool any = store_bounds(only ? only : whole->store, box);
            store_free(only);
            if (!any) break;
        }
        if (e->kind == EDIT_LAYER_SHIFT) { a.m[2] = e->a; a.m[5] = e->b; }
        if (e->kind == EDIT_LAYER_TURN) a = affine_turn((Turn)e->a, box);
        if (e->kind == EDIT_LAYER_SCALE) {
            a = affine_about((box[0] + box[2]) / 2.0, (box[1] + box[3]) / 2.0, e->m[0], e->m[1], e->m[2]);
            a.m[2] += e->m[3];
            a.m[5] += e->m[4];
            if (e->c) memcpy(a.m, e->m, sizeof a.m);
        }
        if (part) { transform_part(c, l, from, whole, e, &a); break; }
        if (bk >= 0) rewind_to(c, from);
        return move_layer(p, c, old, k, (Way){ a, e->kind == EDIT_LAYER_SHIFT ? GO_MOVE : e->kind == EDIT_LAYER_TURN ? GO_TURN : GO_FREE, e->b != 0 }, refused);
    }
    default: break;
    }
    return true;
}

/* What was tied to a point of a curve goes on tied to the one that is there now, whatever its number. */
static void keep_points(Canvas *c, const Guide *old, const Guide *now)
{
    if (old->curve->n == now->curve->n) return;
    for (int i = 0; i < c->relation.n; i++) for (int q = 0; q < 2; q++) {
        End *e = q ? &c->relation.v[i].b : &c->relation.v[i].a;
        int k = e->part - KEY_POINT, to = -1;
        if (e->kind != END_GUIDE || e->id != old->id || k < 0 || k >= old->curve->n) continue;
        for (int j = 0; j < now->curve->n; j++) if (!memcmp(now->curve->pt[j], old->curve->pt[k], sizeof *old->curve->pt)) to = j;
        e->part = to < 0 ? KEY_POINT + now->curve->n : KEY_POINT + to;
    }
}

/* Relations with a place that is not there any more. */
static void drop_loose(const Project *p, Canvas *c)
{
    double x, y;
    for (int i = c->relation.n - 1; i >= 0; i--) for (int q = 0; q < 2; q++) {
        const End *e = q ? &c->relation.v[i].b : &c->relation.v[i].a;
        int g = e->kind == END_GUIDE && e->part ? canvas_find_guide(c, e->id) : -1;
        if (g >= 0 && !guide_key(&c->guide.v[g], p->aspect, e->part, &x, &y)) { vec_remove(&c->relation, i); break; }
    }
}

static bool on_guides(Project *p, int i, const Edit *e, const Project *base, const char **refused)
{
    const Canvas *old = p->canvas.v[i];
    int b = base ? project_find(base, old->id) : -1;
    const Canvas *from = b < 0 ? NULL : base->canvas.v[b];
    if (e->kind == EDIT_GUIDE_ADD || (e->kind == EDIT_GUIDE_PUT && e->a < 0)) {
        Guide g = e->kind == EDIT_GUIDE_PUT ? e->guide : guide_line(e->b ? e->v : old->w / 2., e->b ? old->h / 2. : e->v, e->b ? 90 : 0);
        if (!guide_tidy(&g)) return false;
        if (!g.id || canvas_find_guide(old, g.id) >= 0) g.id = doc_new_id();
        if (canvas_find_layer(old, g.layer) < 0) g.layer = 0;
        guide_hold(&g);
        Canvas *c = project_edit(p, i);
        vec_push(&c->guide, g);
        return true;
    }
    if (e->kind == EDIT_GUIDE_CLEAR) {
        if (!old->guide.n) return false;
        Canvas *c = project_edit(p, i);
        while (c->guide.n) canvas_remove_guide(c, c->guide.n - 1);
        return true;
    }
    if (e->a < 0 || e->a >= old->guide.n) return false;
    Guide g = old->guide.v[e->a];
    if (e->kind == EDIT_GUIDE_LAYER) {
        if (g.layer == (u32)e->b || (e->b && canvas_find_layer(old, (u32)e->b) < 0)) return false;
        project_edit(p, i)->guide.v[e->a].layer = (u32)e->b;
        return true;
    }
    if (e->kind == EDIT_GUIDE_DELETE) {
        Canvas *c = project_edit(p, i);
        rewind_to(c, from);
        canvas_remove_guide(c, e->a);
        return true;
    }
    if (e->kind == EDIT_GUIDE_MOVE) { double at; char axis = guide_axis(&g, &at); if (!axis) return false; *(axis == 'x' ? &g.x : &g.y) = e->v; }
    else g = e->guide;
    g.id = old->guide.v[e->a].id;
    g.layer = old->guide.v[e->a].layer;
    if (!guide_tidy(&g) || guide_same(&g, &old->guide.v[e->a])) return false;
    Canvas *c = project_edit(p, i);
    rewind_to(c, from);
    Guide *own = &c->guide.v[e->a];
    End pin = { .kind = END_GUIDE, .id = g.id, .part = e->b };
    /* one of its ends was dragged: the rest of it goes as little as it can */
    if (e->b && g.shape == GUIDE_LINE && g.length && own->length && !g.layer && guide_key(&g, p->aspect, e->b, &pin.x, &pin.y)) return settle_at(p, c, old, (End){ .kind = END_ORIGIN }, &pin, 0, NULL, refused);
    if (own->curve && g.curve) keep_points(c, own, &g);
    guide_hold(&g);
    guide_leave(own);
    *own = g;
    drop_loose(p, c);
    return settle(p, c, old, (End){ .kind = END_GUIDE, .id = g.id }, 0, NULL, refused);
}

/* ---- what ties them ---- */

static void point_of(const Canvas *c, double aspect, End *n, int which)
{
    int k = canvas_find_layer(c, n->id);
    RefFrame f;
    if (n->kind != END_LAYER || k < 0) return;
    if (!n->part) n->part = 1 + iclamp(which, 0, SPOTS - 1);
    n->part = iclamp(n->part, 1, SPOTS);
    if (!refs_layer(c, &c->layer.v[k], &f)) refs_canvas(c, &f);        /* nothing yet: all it could have */
    refs_place(&f, aspect, n->part - 1, &n->x, &n->y, &n->angle);
}

/* The first one stays; of the length of a line, the end it begins at. */
static bool settle_tie(Project *p, Canvas *c, const Canvas *old, const Relation *r, const char **refused)
{
    End pin = r->a;
    int g = r->a.kind == END_GUIDE && r->b.kind == END_GUIDE && r->a.id == r->b.id ? canvas_find_guide(c, r->a.id) : -1;
    if (g < 0 || !guide_key(&c->guide.v[g], p->aspect, pin.part, &pin.x, &pin.y)) return settle(p, c, old, r->a, r->id, NULL, refused);
    return settle_at(p, c, old, (End){ .kind = END_ORIGIN }, &pin, r->id, NULL, refused);
}

static bool on_relations(Project *p, int i, const Edit *e, const char **refused)
{
    const Canvas *old = p->canvas.v[i];
    int k = 0;
    if (e->kind == EDIT_RELATION_ADD) {
        Relation r = e->relation;
        if (r.id) for (int q = 0; q < old->relation.n; q++) if (old->relation.v[q].id == r.id) r.id = 0;
        if (!r.id) r.id = doc_new_id();
        point_of(old, p->aspect, &r.a, e->b);
        point_of(old, p->aspect, &r.b, e->c);
        if (!relation_tidy(old, p->aspect, &r)) { *refused = "relation.senseless"; return false; }
        for (int q = 0; q < old->relation.n; q++) if (relation_same(&r, &old->relation.v[q])) { *refused = "relation.already"; return false; }
        Canvas *c = project_edit(p, i);
        vec_push(&c->relation, r);
        return settle_tie(p, c, old, &r, refused);
    }
    while (k < old->relation.n && old->relation.v[k].id != (u32)e->a) k++;
    if (e->kind == EDIT_RELATION_DELETE) {
        if (e->a ? k == old->relation.n : !old->relation.n) return false;
        Canvas *c = project_edit(p, i);
        if (e->a) vec_remove(&c->relation, k); else c->relation.n = 0;
        return true;
    }
    if (k < old->relation.n && e->kind == EDIT_RELATION_PLACE) {
        if (!isfinite(e->v) || fabs(e->v) > 1e6 || old->relation.v[k].away == e->v) return false;
        project_edit(p, i)->relation.v[k].away = e->v;
        return true;
    }
    if (k == old->relation.n || !isfinite(e->v) || fabs(e->v) > 1e6 || old->relation.v[k].value == e->v) return false;
    if (old->relation.v[k].kind != REL_DISTANCE && old->relation.v[k].kind != REL_ANGLE) return false;
    Canvas *c = project_edit(p, i);
    Relation *r = &c->relation.v[k];
    bool angle = r->kind == REL_ANGLE;
    r->value = angle ? fmod(fmod(e->v, 180) + 180, 180) : e->v;
    if (!settle_tie(p, c, old, r, refused)) return false;
    r->value = fabs(r->value);
    return true;
}
/* ---- how they are arranged ---- */

static void delete_node(Canvas *c, u32 id)
{
    int l = canvas_find_layer(c, id), g = canvas_find_guide(c, id), k = canvas_find_group(c, id);
    if (l >= 0) canvas_remove_layer(c, l);
    if (g >= 0) canvas_remove_guide(c, g);
    if (k >= 0) vec_remove(&c->group, k);
}

static bool on_tree(Project *p, int i, const Edit *e, const char **refused)
{
    const Canvas *old = p->canvas.v[i];
    const u32 *id = e->ids ? e->ids : &e->node;
    int n = e->ids ? e->nids : e->node != 0;
    for (int k = 0; k < n; k++) if (nest_find(old, id[k]) < 0) return false;
    if (e->kind == EDIT_NODE_REFS) {
        int l = e->node ? canvas_find_layer(old, e->node) : -1;
        if ((e->node && l < 0) || (l >= 0 ? old->layer.v[l].marks : old->marks) == (e->a & REFS_ALL)) return false;
        Canvas *c = project_edit(p, i);
        *(l >= 0 ? &c->layer.v[l].marks : &c->marks) = (u8)(e->a & REFS_ALL);
        return true;
    }
    if (e->kind == EDIT_GROUP_ADD) return nest_group(project_edit(p, i), doc_new_id(), e->text, id, n);
    if (!n) return false;
    if (e->kind == EDIT_NODE_MOVE) {
        /* already there */
        int t = nest_find(old, id[0]), end = nest_end(old, t);
        bool last = end == old->tree.n || old->tree.v[end].up != e->up;
        if (n == 1 && old->tree.v[t].up == e->up && (e->before == id[0] || (e->before ? !last && old->tree.v[end].id == e->before : last))) return false;
        return nest_move(project_edit(p, i), id, n, e->up, e->before);
    }
    if (e->kind == EDIT_NODE_DELETE) {
        /* with a group goes what is in it; a guide that goes with a layer stays when only the layer goes */
        u8 *goes = mem_alloc((size_t)old->tree.n);
        for (int k = 0; k < n; k++) {
            int t = nest_find(old, id[k]), end = old->tree.v[t].kind == NEST_GROUP ? nest_end(old, t) : t + 1;
            memset(goes + t, 1, (size_t)(end - t));
        }
        int layers = 0;
        bool still = false;
        for (int t = 0; t < old->tree.n; t++) if (goes[t] && old->tree.v[t].kind == NEST_LAYER) { layers++; still |= layer_still(&old->layer.v[canvas_find_layer(old, old->tree.v[t].id)]); }
        if (still || layers == old->layer.n) *refused = still ? "layer.is.locked" : "layer.last";
        else {
            Canvas *c = project_edit(p, i);
            for (int t = 0; t < old->tree.n; t++) if (goes[t]) delete_node(c, old->tree.v[t].id);
        }
        mem_free(goes);
        return !*refused;
    }
    if (e->kind == EDIT_GROUP_BREAK || e->kind == EDIT_GROUP_FOLD) {
        int k = canvas_find_group(old, id[0]);
        if (k < 0 || (e->kind == EDIT_GROUP_FOLD && old->group.v[k].folded == !!e->a)) return false;
        Canvas *c = project_edit(p, i);
        if (e->kind == EDIT_GROUP_BREAK) nest_ungroup(c, id[0]); else c->group.v[k].folded = e->a != 0;
        return true;
    }
    Canvas *c = project_edit(p, i);
    bool changed = false;
    for (int t = 0; t < n; t++) {
        int l = canvas_find_layer(c, id[t]), g = canvas_find_guide(c, id[t]), k = canvas_find_group(c, id[t]);
        if (e->kind == EDIT_NODE_NAME) {
            if (g < 0 && !e->text[0]) return false;
            char *name = l >= 0 ? c->layer.v[l].name : g >= 0 ? c->guide.v[g].name : c->group.v[k].name;
            str_copy(name, l >= 0 ? sizeof c->layer.v[l].name : g >= 0 ? sizeof c->guide.v[g].name : sizeof c->group.v[k].name, e->text);
            return true;
        }
        bool hide = e->kind == EDIT_NODE_HIDDEN, to = e->a != 0;
        bool *flag = l >= 0 ? hide ? &c->layer.v[l].hidden : &c->layer.v[l].locked : g >= 0 ? hide ? &c->guide.v[g].hidden : &c->guide.v[g].locked : hide ? &c->group.v[k].hidden : &c->group.v[k].locked;
        changed |= *flag != to;
        *flag = to;
    }
    return changed;
}

Project *edit_apply(const Project *now, const Edit *e, const Project *base, bool *undoable, const char **refused)
{
    int i = e->canvas ? project_find(now, e->canvas) : now->active;
    *undoable = e->kind != EDIT_CANVAS_CHOOSE && e->kind != EDIT_LAYER_CHOOSE && e->kind != EDIT_LAYER_ON_MASK && e->kind != EDIT_GROUP_FOLD;
    if (i < 0) return NULL;
    Project *p = project_copy(now);
    bool changed;
    if (e->kind == EDIT_PROJECT) {
        if (e->text[0]) str_copy(p->name, sizeof p->name, e->text);
        p->mode = (ColorMode)iclamp(e->a, 0, CM_COUNT - 1);
        p->print = (Print)iclamp(e->b, 0, PRINT_COUNT - 1);
        p->unit = (Unit)iclamp(e->c, 0, UNIT_COUNT - 1);
        if (e->v >= 1) p->dpi = e->v;
        if (e->m[0] > 0) p->aspect = e->m[0];
        if (e->d > 0) p->media = (Media)iclamp(e->d - 1, 0, MEDIA_COUNT - 1);
        changed = p->media != now->media || strcmp(p->name, now->name) || p->mode != now->mode || p->print != now->print || p->unit != now->unit || p->dpi != now->dpi || p->aspect != now->aspect;
        for (int k = 0; p->aspect != now->aspect && k < p->canvas.n; k++) if (p->canvas.v[k]->relation.n) relations_measure(project_edit(p, k), p->aspect);
    }
    else if (e->kind == EDIT_RESOURCE_ADD) {
        changed = e->path[0] != 0;
        for (int k = 0; k < p->res.n; k++) changed &= _stricmp(p->res.v[k].path, e->path) != 0;
        if (changed) project_add_resource(p, e->path, NULL);
    }
    else if (e->kind == EDIT_RESOURCE_DELETE) {
        changed = e->a >= 0 && e->a < p->res.n;
        if (changed) vec_remove(&p->res, e->a);
    }
    else if (e->kind == EDIT_CANVAS_NAME || e->kind == EDIT_CANVAS_SIZE || e->kind == EDIT_CANVAS_PAPER || e->kind == EDIT_CANVAS_TURN) changed = on_canvas(p, i, e);
    else if (e->kind == EDIT_SELECT) changed = on_selection(p, i, e, base);
    else if (e->kind < EDIT_LAYER_ADD) changed = on_canvases(p, i, e);
    else if (e->kind == EDIT_LAYER_ORIGIN || (e->kind == EDIT_LAYER_RASTER && e->store)) changed = on_origin(p, i, e, refused);
    else if (e->kind == EDIT_LAYER_TWIN) changed = on_twin(p, i, e);
    else if (e->kind >= EDIT_LETTER_NEW && e->kind <= EDIT_LETTER_PICK) changed = on_letter(p, i, e, refused);
    else if (e->kind < EDIT_GUIDE_ADD) changed = on_layers(p, i, e, base, refused);
    else if (e->kind < EDIT_RELATION_ADD) changed = on_guides(p, i, e, base, refused);
    else if (e->kind < EDIT_NODE_MOVE) changed = on_relations(p, i, e, refused);
    else changed = on_tree(p, i, e, refused);
    if (changed && e->kind >= EDIT_CANVAS_ADD && (e->kind < EDIT_GUIDE_ADD || e->kind == EDIT_NODE_DELETE)) leave_resources(p);
    for (int k = 0; changed && k < p->canvas.n; k++) {
        int o = project_find(now, p->canvas.v[k]->id);
        if (o >= 0 && now->canvas.v[o] == p->canvas.v[k]) continue;
        nest_arrange(p->canvas.v[k]);
        for (int q = 0; q < p->canvas.v[k]->layer.n; q++) number_effects(&p->canvas.v[k]->layer.v[q], false);
        work_out(p, k);
        bool moved;
        edit_refit(p, k, &moved);
    }
    if (changed) return p;
    project_free(p);
    return NULL;
}

void edit_free(Edit *e)
{
    canvas_free(e->made);
    origin_free(e->origin);
    form_free(e->form);
    store_free(e->store);
    effects_free(e->fx);
    guide_leave(&e->guide);
    mem_free(e->ids);
    if (e->select) vec_free(&e->select->pt);
    mem_free(e->select);
    mem_free(e);
}

void edit_select(Selection s, u32 gesture)
{
    Selection *own = mem_alloc(sizeof *own);
    *own = s;
    edit_do((Edit){ .kind = EDIT_SELECT, .select = own, .gesture = gesture });
}
