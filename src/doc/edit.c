#include "doc/edit.h"
#include "core/str.h"
#include "doc/blend.h"
#include "doc/transform.h"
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
        Block *s = store_get(l->store, tx, ty);
        bool plain = j->lower && k == j->from;          /* keeps its opacity and its mode as they are */
        if (!s || (!plain && (l->hidden || !l->opacity))) continue;
        if (plain) { b = block_copy(s); continue; }
        if (!b && !(b = block_new())) return;
        blend_row(b->px, s->px, TILE * TILE, l->blend, (u32)(l->opacity * 255 + 50) / 100);
    }
    j->out->at[i] = b;
}

static Store *join(const Canvas *c, int from, int to, bool lower)
{
    int x0 = 0, y0 = 0, x1 = c->tw, y1 = c->th;
    for (int i = from; i <= to; i++) {
        const Store *s = c->layer.v[i].store;
        x0 = imin(x0, s->x0); y0 = imin(y0, s->y0);
        x1 = imax(x1, s->x0 + s->w); y1 = imax(y1, s->y0 + s->h);
    }
    Join j = { c, from, to, store_new(x0, y0, x1 - x0, y1 - y0), lower };
    jobs_for(j.out->w * j.out->h, join_block, &j);
    return j.out;
}

static void put_store(Layer *l, Store *s) { store_free(l->store); l->store = s; }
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

static void resize(Canvas *c, int w, int h, int dx, int dy)
{
    c->w = iclamp(w, 1, CANVAS_MOST);
    c->h = iclamp(h, 1, CANVAS_MOST);
    c->tw = (c->w + TILE - 1) / TILE;
    c->th = (c->h + TILE - 1) / TILE;
    const Affine a = { { 1, 0, dx, 0, 1, dy } };
    for (int i = 0; i < c->layer.n; i++) {
        put_store(&c->layer.v[i], store_shift(c->layer.v[i].store, dx, dy, c->tw, c->th));
        carry(&c->layer.v[i], c->layer.v[i].origin, &a);
    }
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
        put_store(&c->layer.v[i], store_affine(c->layer.v[i].store, &a, false, c->tw, c->th));
        carry(&c->layer.v[i], c->layer.v[i].origin, &a);
    }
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
            put_store(&n->layer.v[k], store_copy(old->layer.v[k].store));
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
    Store *s = e->store ? fitting(c, e->store) : media_draw(p, e->origin, c->tw, c->th);
    if (!s) s = store_new(0, 0, c->tw, c->th);
    origin_name(e->origin, name, sizeof name);
    Layer *l = k < 0 ? new_layer(c, e->layer, name) : &c->layer.v[k];
    if (l->origin) origin_name(l->origin, was, sizeof was);
    if (!strcmp(l->name, was)) str_copy(l->name, sizeof l->name, name);     /* nobody gave it another */
    put_store(l, s);
    put_origin(l, origin_ref(e->origin));
    return true;
}

static bool on_layers(Project *p, int i, const Edit *e, const Project *base, const char **refused)
{
    const Canvas *old = p->canvas.v[i];
    int k = e->layer ? canvas_find_layer(old, e->layer) : old->active;
    if (k < 0) return false;
    const Layer *was = &old->layer.v[k];
    bool touches = e->kind == EDIT_LAYER_DELETE || e->kind == EDIT_LAYER_CLEAR || e->kind == EDIT_LAYER_SHIFT || e->kind == EDIT_LAYER_MERGE
                || e->kind == EDIT_LAYER_TURN || e->kind == EDIT_LAYER_SCALE || e->kind == EDIT_LAYER_RASTER;
    int box[4];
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
    case EDIT_LAYER_CLEAR: if (!store_bytes(was->store)) return false; break;
    case EDIT_LAYER_SHIFT: if (!base && !e->a && !e->b) return false; break;
    case EDIT_LAYER_TURN: if (e->a < 0 || e->a >= TURN_COUNT || !store_bounds(was->store, box)) return false; break;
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
        n.store = store_copy(l->store);
        origin_ref(n.origin);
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
    case EDIT_LAYER_CLEAR: put_store(l, store_new(0, 0, c->tw, c->th)); put_origin(l, NULL); break;
    case EDIT_LAYER_RASTER: put_origin(l, NULL); break;
    case EDIT_LAYER_TURN: {
        Affine a = affine_turn((Turn)e->a, box);
        put_store(l, store_affine(l->store, &a, false, c->tw, c->th));
        carry(l, l->origin, &a);
        break;
    }
    case EDIT_LAYER_SHIFT: case EDIT_LAYER_SCALE: {
        const Store *from = l->store;
        const Origin *origin = l->origin;
        int b = base ? project_find(base, c->id) : -1, bl = b < 0 ? -1 : canvas_find_layer(base->canvas.v[b], l->id);
        if (bl >= 0) { from = base->canvas.v[b]->layer.v[bl].store; origin = base->canvas.v[b]->layer.v[bl].origin; }
        if (e->kind == EDIT_LAYER_SHIFT) {
            put_store(l, store_shift(from, e->a, e->b, c->tw, c->th));
            carry(l, origin, &(Affine){ { 1, 0, e->a, 0, 1, e->b } });
            break;
        }
        if (!store_bounds(from, box)) break;
        Affine a = affine_about((box[0] + box[2]) / 2.0, (box[1] + box[3]) / 2.0, e->m[0], e->m[1], e->m[2]);
        carry(l, origin, &a);
        Store *again = origin ? media_draw(p, l->origin, c->tw, c->th) : NULL;
        if (!again) put_origin(l, NULL);            /* what it came from is gone: these pixels are all there is */
        put_store(l, again ? again : store_affine(from, &a, e->b != 0, c->tw, c->th));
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
    *undoable = e->kind != EDIT_CANVAS_CHOOSE && e->kind != EDIT_LAYER_CHOOSE;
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
    else if (e->kind < EDIT_LAYER_ADD) changed = on_canvases(p, i, e);
    else if (e->kind == EDIT_LAYER_ORIGIN || (e->kind == EDIT_LAYER_RASTER && e->store)) changed = on_origin(p, i, e, refused);
    else if (e->kind < EDIT_GUIDE_ADD) changed = on_layers(p, i, e, base, refused);
    else changed = on_guides(p, i, e);
    if (changed && e->kind >= EDIT_CANVAS_ADD && e->kind < EDIT_GUIDE_ADD) leave_resources(p);
    if (changed) return p;
    project_free(p);
    return NULL;
}

void edit_free(Edit *e)
{
    canvas_free(e->made);
    origin_free(e->origin);
    store_free(e->store);
    mem_free(e);
}
