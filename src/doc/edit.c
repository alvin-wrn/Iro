#include "doc/edit.h"
#include "core/str.h"
#include "doc/blend.h"
#include "doc/dress.h"
#include "doc/part.h"
#include "doc/transform.h"
#include "doc/white.h"
#include "fx/fx.h"
#include "jobs/jobs.h"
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

/* ---- joining layers ---- */

typedef struct { const Canvas *c; int from, to; Store *out; bool lower; } Join;

static void join_block(int i, void *ctx)
{
    const Join *j = ctx;
    int tx = j->out->x0 + i % j->out->w, ty = j->out->y0 + i / j->out->w;
    Block *b = NULL;
    for (int k = j->from; k <= j->to; k++) {
        const Layer *l = &j->c->layer.v[k];
        Block *s = store_get(layer_seen(l), tx, ty);
        bool plain = j->lower && k == j->from;          /* keeps its opacity and its mode as they are */
        const Cover *m = layer_mask(l);
        if (!s || (!plain && (l->hidden || !l->opacity)) || (m && cover_none(m, tx, ty))) continue;
        if (plain) { if ((b = block_copy(s)) != NULL && m) cover_row(b->px, b->px, cover_tile(m, tx, ty), TILE * TILE); continue; }
        if (!b && !(b = block_new())) return;
        u32 room[TILE];
        for (int y = 0; y < TILE; y++) {
            const u32 *px = s->px + y * TILE;
            if (m) { cover_row(room, px, cover_tile(m, tx, ty) + y * TILE, TILE); px = room; }
            blend_row(b->px + y * TILE, px, TILE, l->blend, (u32)(l->opacity * 255 + 50) / 100);
        }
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
    if (from->mask) put_mask(l, cover_move(from->mask, (const double[6]){ 1, 0, dx, 0, 1, dy }, false, c->tw, c->th));
    put_store(l, store_shift(from->store, dx, dy, c->tw, c->th));
    put_shown(l, shown);
    carry(l, from->origin, &(Affine){ { 1, 0, dx, 0, 1, dy } });
}

/* What is selected of it goes where that says. */
static void select_again(Canvas *c, const Cover *from, const double m[6])
{
    Cover *n = NULL, *moved = cover_move(from, m, m[0] != 1 || m[4] != 1, c->tw, c->th);
    if (moved) n = select_make(c, moved, &(Selection){ .kind = SELECT_SHIFT });       /* cuts it at the edges of the canvas */
    cover_free(moved);
    cover_free(c->selected);
    c->selected = n;
}

static void resize(Canvas *c, int w, int h, int dx, int dy)
{
    c->w = iclamp(w, 1, CANVAS_MOST);
    c->h = iclamp(h, 1, CANVAS_MOST);
    c->tw = (c->w + TILE - 1) / TILE;
    c->th = (c->h + TILE - 1) / TILE;
    for (int i = 0; i < c->layer.n; i++) shift(c, &c->layer.v[i], &c->layer.v[i], dx, dy);
    select_again(c, c->selected, (const double[6]){ 1, 0, dx, 0, 1, dy });
    for (int i = 0; i < c->guide.n; i++) {
        Guide *g = &c->guide.v[i];
        g->at += g->vertical ? dx : dy;
        g->x += dx;
        g->y += dy;
    }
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
        if (c->layer.v[i].mask) put_mask(&c->layer.v[i], cover_move(c->layer.v[i].mask, a.m, false, c->tw, c->th));
        put_store(&c->layer.v[i], store_affine(c->layer.v[i].store, &a, false, c->tw, c->th));
        carry(&c->layer.v[i], c->layer.v[i].origin, &a);
    }
    select_again(c, c->selected, a.m);
    for (int i = 0; i < c->guide.n; i++) guide_turn(&c->guide.v[i], a.m, aspect);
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
        for (int k = 0; k < n->layer.n; k++) if (n->layer.v[k].follow) n->layer.v[k].follow = n->layer.v[canvas_find_layer(old, n->layer.v[k].follow)].id;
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
    resize(project_edit(p, i), e->a, e->b, e->c, e->d);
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
    Origin *made = e->a || k < 0 ? origin_ref(e->origin) : with_touches(e->origin, c->layer.v[k].origin);
    Store *s = e->store ? fitting(c, e->store) : media_draw(p, made, c->tw, c->th);
    if (!s) s = store_new(0, 0, c->tw, c->th);
    origin_name(e->origin, name, sizeof name);
    Layer *l = k < 0 ? new_layer(c, e->layer, name) : &c->layer.v[k];
    if (l->origin) origin_name(l->origin, was, sizeof was);
    if (!strcmp(l->name, was)) str_copy(l->name, sizeof l->name, name);     /* nobody gave it another */
    put_store(l, s);
    put_origin(l, made);
    if (e->origin->kind == ORIGIN_TEXT) tell_twins(p, l->twins, l->id, e->origin->text ? e->origin->text : "");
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

/* Shift, turn or scale one layer: from how it is, or how it was in `base`. */
static void transform(Project *p, Canvas *c, Layer *l, const Project *base, const Edit *e, const Affine *a)
{
    int b = base ? project_find(base, c->id) : -1, bl = b < 0 ? -1 : canvas_find_layer(base->canvas.v[b], l->id);
    const Layer *from = bl >= 0 ? &base->canvas.v[b]->layer.v[bl] : l;
    if (e->kind == EDIT_LAYER_SHIFT) { shift(c, l, from, e->a, e->b); return; }
    if (e->kind == EDIT_LAYER_TURN) {
        if (l->mask) put_mask(l, cover_move(l->mask, a->m, false, c->tw, c->th));
        put_store(l, store_affine(l->store, a, false, c->tw, c->th));
        carry(l, l->origin, a);
        return;
    }
    if (from->mask) put_mask(l, cover_move(from->mask, a->m, e->b != 0, c->tw, c->th));
    const Store *store = from->store;
    bool had = from->origin != NULL;
    carry(l, from->origin, a);
    Store *again = had ? media_draw(p, l->origin, c->tw, c->th) : NULL;
    if (!again) put_origin(l, NULL);                    /* what it came from is gone: these pixels are all there is */
    put_store(l, again ? again : store_affine(store, a, e->b != 0, c->tw, c->th));
}

static bool on_layers(Project *p, int i, const Edit *e, const Project *base, const char **refused)
{
    const Canvas *old = p->canvas.v[i];
    int k = e->layer ? canvas_find_layer(old, e->layer) : old->active;
    if (k < 0) return false;
    const Layer *was = &old->layer.v[k];
    bool touches = e->kind == EDIT_LAYER_DELETE || e->kind == EDIT_LAYER_CLEAR || e->kind == EDIT_LAYER_SHIFT || e->kind == EDIT_LAYER_MERGE
                || e->kind == EDIT_LAYER_TURN || e->kind == EDIT_LAYER_SCALE || e->kind == EDIT_LAYER_RASTER || e->kind == EDIT_LAYER_MASK || e->kind == EDIT_LAYER_MASK_BAKE;
    bool part = old->selected && !was->origin;
    int box[4];
    if (was->follow && (e->kind == EDIT_LAYER_SHIFT || e->kind == EDIT_LAYER_TURN || e->kind == EDIT_LAYER_SCALE)) { *refused = "layer.follows"; return false; }
    if (touches && (was->locked || (e->kind == EDIT_LAYER_MERGE && k > 0 && old->layer.v[k - 1].locked))) { *refused = "layer.is.locked"; return false; }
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
    case EDIT_LAYER_RASTER: if (!was->origin) return false; break;
    case EDIT_LAYER_UNTOUCH: if (!was->origin || !was->origin->touches) return false; break;
    case EDIT_LAYER_CLEAR:
        if (!store_bytes(was->store)) return false;
        if (old->selected && was->origin) { *refused = was->origin->kind == ORIGIN_TEXT ? "layer.is.text" : "layer.is.image"; return false; }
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
        n.locked = false;
        add_name(n.name, sizeof n.name, l->name, e->text);
        vec_insert(&c->layer, k + 1, n);
        c->active = k + 1;
        break;
    }
    case EDIT_LAYER_DELETE: canvas_remove_layer(c, k); break;
    case EDIT_LAYER_CHOOSE: c->active = k; break;
    case EDIT_LAYER_NAME: str_copy(l->name, sizeof l->name, e->text); break;
    case EDIT_LAYER_ORDER: {
        Layer m = *l;
        int to = iclamp(e->a, 0, c->layer.n - 1);
        u32 active = canvas_layer(c)->id;
        vec_remove(&c->layer, k);
        vec_insert(&c->layer, to, m);
        c->active = canvas_find_layer(c, active);
        break;
    }
    case EDIT_LAYER_OPACITY: l->opacity = iclamp(e->a, 0, 100); break;
    case EDIT_LAYER_BLEND: l->blend = (Blend)e->a; break;
    case EDIT_LAYER_HIDDEN: l->hidden = e->a != 0; break;
    case EDIT_LAYER_LOCKED: l->locked = e->a != 0; break;
    case EDIT_LAYER_KEEP_ALPHA: l->keep_alpha = e->a != 0; break;
    case EDIT_LAYER_MERGE:
        put_store(&c->layer.v[k - 1], join(c, k - 1, k, true));
        put_origin(&c->layer.v[k - 1], NULL);
        put_effects(&c->layer.v[k - 1], NULL);
        put_mask(&c->layer.v[k - 1], NULL);
        for (int q = 0; q < c->layer.n; q++) if (q != k - 1 && c->layer.v[q].follow == c->layer.v[k].id) c->layer.v[q].follow = c->layer.v[k - 1].id;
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
        put_origin(l, NULL);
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
    case EDIT_LAYER_MASK_BAKE: put_store(l, part_take(l->store, l->mask, false)); put_mask(l, NULL); put_origin(l, NULL); break;
    case EDIT_LAYER_MASK_OFF: l->mask_off = e->a != 0; break;
    case EDIT_LAYER_ON_MASK: l->on_mask = e->a != 0; break;
    case EDIT_LAYER_RASTER: put_origin(l, NULL); break;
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
        if (l->shown) { put_store(l, store_copy(l->shown)); put_origin(l, NULL); }
        put_effects(l, NULL);
        break;
    case EDIT_LAYER_WHITE: put_effects(l, white_effects(c, l, e->a, e->b, e->c)); break;
    case EDIT_LAYER_FOLLOW: l->follow = (u32)e->a; break;
    case EDIT_LAYER_TURN: case EDIT_LAYER_SHIFT: case EDIT_LAYER_SCALE: {
        Affine a = { { 1, 0, 0, 0, 1, 0 } };
        int bi = base ? project_find(base, c->id) : -1, bk = bi < 0 ? -1 : canvas_find_layer(base->canvas.v[bi], l->id);
        const Canvas *from = bk >= 0 ? base->canvas.v[bi] : c;
        const Layer *whole = bk >= 0 ? &from->layer.v[bk] : l;
        part = from->selected && !whole->origin;
        if (e->kind != EDIT_LAYER_SHIFT) {
            Store *only = part ? part_take(whole->store, from->selected, false) : NULL;
            bool any = store_bounds(only ? only : whole->store, box);
            store_free(only);
            if (!any) break;
        }
        if (e->kind == EDIT_LAYER_SHIFT) { a.m[2] = e->a; a.m[5] = e->b; }
        if (e->kind == EDIT_LAYER_TURN) a = affine_turn((Turn)e->a, box);
        if (e->kind == EDIT_LAYER_SCALE) a = affine_about((box[0] + box[2]) / 2.0, (box[1] + box[3]) / 2.0, e->m[0], e->m[1], e->m[2]);
        if (part) { transform_part(c, l, from, whole, e, &a); break; }
        for (int q = 0; q < c->layer.n; q++) if (q == k || canvas_follows(c, c->layer.v[q].id, l->id)) transform(p, c, &c->layer.v[q], base, e, &a);
        break;
    }
    default: break;
    }
    return true;
}

static bool on_guides(Project *p, int i, const Edit *e)
{
    const Canvas *old = p->canvas.v[i];
    if (e->kind == EDIT_GUIDE_ADD) {
        Guide g = { .vertical = e->b != 0, .at = e->v };
        Canvas *c = project_edit(p, i);
        vec_push(&c->guide, g);
        return true;
    }
    if (e->kind == EDIT_GUIDE_PUT) {
        Guide g = e->guide;
        if (!guide_tidy(&g) || e->a >= old->guide.n || (e->a >= 0 && guide_same(&g, &old->guide.v[e->a]))) return false;
        Canvas *c = project_edit(p, i);
        if (e->a < 0) vec_push(&c->guide, g); else c->guide.v[e->a] = g;
        return true;
    }
    if (e->kind == EDIT_GUIDE_CLEAR) {
        if (!old->guide.n) return false;
        project_edit(p, i)->guide.n = 0;
        return true;
    }
    if (e->a < 0 || e->a >= old->guide.n || (e->kind == EDIT_GUIDE_MOVE && old->guide.v[e->a].at == e->v)) return false;
    Canvas *c = project_edit(p, i);
    if (e->kind == EDIT_GUIDE_MOVE) c->guide.v[e->a].at = e->v;
    else vec_remove(&c->guide, e->a);
    return true;
}

Project *edit_apply(const Project *now, const Edit *e, const Project *base, bool *undoable, const char **refused)
{
    int i = e->canvas ? project_find(now, e->canvas) : now->active;
    *undoable = e->kind != EDIT_CANVAS_CHOOSE && e->kind != EDIT_LAYER_CHOOSE && e->kind != EDIT_LAYER_ON_MASK;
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
    else if (e->kind < EDIT_GUIDE_ADD) changed = on_layers(p, i, e, base, refused);
    else changed = on_guides(p, i, e);
    if (changed && e->kind >= EDIT_CANVAS_ADD && e->kind < EDIT_GUIDE_ADD) leave_resources(p);
    for (int k = 0; changed && k < p->canvas.n; k++) {
        int o = project_find(now, p->canvas.v[k]->id);
        if (o < 0 || now->canvas.v[o] != p->canvas.v[k]) canvas_dress(p->canvas.v[k]);
    }
    if (changed) return p;
    project_free(p);
    return NULL;
}

void edit_free(Edit *e)
{
    canvas_free(e->made);
    origin_free(e->origin);
    store_free(e->store);
    effects_free(e->fx);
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
