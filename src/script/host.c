#include "script/host.h"
#include "doc/shape.h"
#include "i18n/lang.h"
#include "platform/win.h"

/* ---- where things are ---- */

bool host_find(const Project *p, u32 id, Spot *o)
{
    memset(o, 0, sizeof *o);
    o->p = p;
    if (!p || !id) return false;
    if (p->id == id) { o->kind = T_PROJECT; return true; }
    for (int i = 0; i < p->canvas.n; i++) {
        const Canvas *c = p->canvas.v[i];
        int k;
        o->c = c;
        o->canvas = i;
        if (c->id == id) { o->kind = T_CANVAS; o->at = i; return true; }
        if ((k = canvas_find_layer(c, id)) >= 0) { o->kind = T_LAYER; o->at = k; o->l = &c->layer.v[k]; return true; }
        if ((k = canvas_find_guide(c, id)) >= 0) { o->kind = T_GUIDE; o->at = k; o->g = &c->guide.v[k]; return true; }
        if ((k = canvas_find_group(c, id)) >= 0) { o->kind = T_GROUP; o->at = k; o->group = &c->group.v[k]; return true; }
        for (k = 0; k < c->relation.n; k++) if (c->relation.v[k].id == id) { o->kind = T_RELATION; o->at = k; o->r = &c->relation.v[k]; return true; }
        for (k = 0; k < c->layer.n; k++) {
            const Effects *e = c->layer.v[k].fx;
            for (int q = 0; e && q < e->n; q++) if (e->v[q].id == id) { o->kind = T_EFFECT; o->l = &c->layer.v[k]; o->fx = &e->v[q]; o->at = q; o->of = k; return true; }
            const Origin *w = c->layer.v[k].origin;
            const Form *rail = w && w->kind == ORIGIN_TEXT ? origin_drawn(w) : NULL;
            for (int n = 0; rail && n < rail->nodes; n++) if (rail->node[n].id == id) {
                o->kind = T_NODE; o->l = &c->layer.v[k]; o->of = k; o->form = rail; o->node = &rail->node[n]; o->at = n;
                return true;
            }
            for (int q = 0; w && q < w->forms; q++) {
                const Form *f = w->form[q].f;
                int n = -1;
                if (f->id != id) { for (n = 0; n < f->nodes && f->node[n].id != id;) n++; if (n == f->nodes) continue; }
                o->kind = n < 0 ? T_LETTER : T_NODE;
                o->l = &c->layer.v[k];
                o->of = k;
                o->form = f;
                o->node = n < 0 ? NULL : &f->node[n];
                o->at = n < 0 ? q : n;
                return true;
            }
        }
    }
    memset(o, 0, sizeof *o);
    return false;
}

bool host_spot(Script *s, Thing t, Spot *o)
{
    if (host_find(run_project(), t.id, o)) return true;
    return script_fail(s, "script.gone", "");
}

bool host_edit(Script *s, Edit e, bool whole)
{
    const char *why;
    bool ok = run_edit(&e, whole, &why);
    Edit *own = mem_alloc(sizeof *own);         /* so that what it holds goes in the only place that knows how */
    *own = e;
    edit_free(own);
    script_touch(s);
    return ok || script_fail(s, why, "");
}

/* ---- formulas ---- */

#define ROUNDS 4                /* what is worked out may move something that another one had looked at */

static bool work_out(Script *s, int i)
{
    Host *h = host_of(s);
    const Bind b = run_project()->rules->bind.v[i];     /* they are as many and in the same order until all is settled */
    Spot at;
    Value v;
    if (h->state[i] == DONE || h->state[i] == GONE) return true;
    if (h->state[i] == NOW_) return script_fail(s, "script.cycle", b.prop);
    if (++h->tries[i] > ROUNDS) { h->state[i] = DONE; return true; }
    h->state[i] = NOW_;
    if (!host_find(run_project(), b.id, &at)) { h->state[i] = GONE; return true; }
    const Thing t = { at.kind, b.id, 0 };
    bool ok = script_formula(s, b.formula, &v), size = !strcmp(b.prop, "width") || !strcmp(b.prop, "height");
    Value now;
    if (ok && prop_get(s, t, b.prop, &now) && (v_same(&now, &v) || (size && at.kind == T_LAYER && v.kind == V_NUMBER && v.as.n == b.value && now.as.n == b.came))) { h->state[i] = DONE; return true; }
    ok = ok && prop_set(s, t, b.prop, &v);
    if (ok && size && at.kind == T_LAYER && prop_get(s, t, b.prop, &now)) {
        Rules *r = rules_new(run_project()->rules);
        r->bind.v[i].value = v.as.n;
        r->bind.v[i].came = now.as.n;
        run_rules(r);
    }
    h->state[i] = DONE;
    return ok;
}

/* The size of a layer comes from what it says and how. */
static bool of_text(const char *p) { return !strcmp(p, "text") || !strcmp(p, "size") || !strcmp(p, "font") || !strcmp(p, "style") || !strcmp(p, "leading") || !strcmp(p, "tracking") || !strcmp(p, "wrap") || !strcmp(p, "wrap_height") || !strcmp(p, "valign") || !strcmp(p, "flow") || !strcmp(p, "columns") || !strcmp(p, "fit") || !strcmp(p, "curve") || !strcmp(p, "frame") || !strcmp(p, "slide") || !strcmp(p, "rise") || !strcmp(p, "fallbacks") || !strcmp(p, "stroke_width") || !strcmp(p, "path"); }
static bool of_place(const char *p) { return !strcmp(p, "x") || !strcmp(p, "y") || !strcmp(p, "width") || !strcmp(p, "height"); }

bool host_first(Script *s, u32 id, const char *prop)
{
    Host *h = host_of(s);
    const Rules *r = run_project() ? run_project()->rules : NULL;
    if (!r) return true;
    if (!h->settling) return host_settle(s);
    host_note(h);
    r = run_project()->rules;
    bool place = of_place(prop);
    for (int i = 0; i < r->bind.n; i++) {
        if (r->bind.v[i].id != id) continue;
        if ((!strcmp(r->bind.v[i].prop, prop) || (place && of_text(r->bind.v[i].prop))) && !work_out(s, i)) return false;
    }
    return true;
}

bool host_settle(Script *s)
{
    Host *h = host_of(s);
    if (h->settling) return true;
    host_note(h);
    int first = 0;
    while (first < h->states && h->state[first] != NOT_YET) first++;
    if (first == h->states) return true;
    bool ok = true, gone = false;
    h->settling = true;
    memset(h->tries, 0, (size_t)h->states);
    script_touch(s);
    for (bool more = true; more && ok;) {
        more = false;
        for (int i = first; i < h->states && ok; i++) {
            if (h->state[i] != NOT_YET) continue;
            more = true;
            ok = work_out(s, i);
            if (!ok && script_failed(s)) {
                /* a thing it speaks of is not there any more: what it was is what it is */
                if (script_gone(s)) { script_forgive(s); h->state[i] = GONE; ok = true; }
                else if (h->lenient) { script_forgive(s); h->state[i] = DONE; ok = true; }
            }
            host_note(h);
        }
        first = 0;
    }
    for (int i = 0; i < h->states; i++) gone |= h->state[i] == GONE;
    if (ok && gone) {
        const Rules *old = run_project()->rules;
        Rules *r = rules_new(old);
        for (int i = h->states - 1; i >= 0; i--) if (h->state[i] == GONE) rules_put_bind(r, old->bind.v[i].id, old->bind.v[i].prop, NULL);
        run_rules(r);
    }
    h->settling = false;
    script_touch(s);
    return ok && (!gone || host_settle(s));
}

/* ---- what the language asks ---- */

/* d1, d2...: the dimensions of the canvas, by their order */
static bool follows(const char *prop) { return !strcmp(prop, "curve") || !strcmp(prop, "frame"); }

static u32 stands(Script *s, const char *name, const char **property)
{
    const Project *p = run_project();
    char *end;
    (void)s;
    if (!p || name[0] != 'd' || name[1] < '1' || name[1] > '9') return 0;
    unsigned long n = strtoul(name + 1, &end, 10);
    const Canvas *c = p->canvas.v[p->active];
    *property = "value";
    return *end || n > (unsigned long)c->relation.n ? 0 : c->relation.v[n - 1].id;
}

static bool by_name(Script *s, const char *name, Value *out)
{
    const Project *p = run_project();
    if (!strcmp(name, "doc")) {
        if (!p) return script_fail(s, "script.no.project", "");
        *out = v_thing(T_CANVAS, p->canvas.v[p->active]->id, 0);
        return true;
    }
    if (make_is(name)) { *out = (Value){ .kind = V_FUNCTION, .as.name = name }; return true; }
    int i = p ? rules_named(p->rules, name) : -1;
    return i >= 0 && script_formula(s, p->rules->param.v[i].formula, out);
}

static bool by_id(Script *s, u32 id, Value *out)
{
    Spot o;
    const Project *p = run_project();
    int i = p ? rules_param(p->rules, id) : -1;
    if (i >= 0) return script_formula(s, p->rules->param.v[i].formula, out);
    if (!host_find(p, id, &o)) return false;
    *out = v_thing((int)o.kind, id, 0);
    return true;
}

static bool get(Script *s, Thing t, const char *name, Value *out)
{
    char w[40];
    snprintf(w, sizeof w, " %s ", name);
    if (strstr(make_verbs(t.kind), w)) { *out = (Value){ .kind = V_FUNCTION, .as.name = name }; return true; }
    return host_first(s, t.id, name) && prop_get(s, t, name, out);
}

static void put_rule(Script *s, u32 id, const char *name, const char *formula)
{
    const Rules *old = run_project()->rules;
    int i = rules_bind(old, id, name);
    if (i < 0 ? !formula : formula && !strcmp(formula, old->bind.v[i].formula)) return;
    Rules *r = rules_new(old);
    rules_put_bind(r, id, name, formula);
    run_rules(r);
    script_touch(s);
}

static bool set(Script *s, Thing t, const char *name, const Value *v, const char *formula)
{
    if (t.sub) return false;
    put_rule(s, t.id, name, NULL);
    if (!prop_set(s, t, name, v)) return false;
    if (!formula) return true;
    if (strlen(name) >= sizeof ((Bind *)0)->prop) return false;
    put_rule(s, t.id, name, formula);
    return host_settle(s);
}

static const char *formula_of(Script *s, Thing t, const char *name)
{
    (void)s;
    const Rules *r = run_project()->rules;
    int i = rules_bind(r, t.id, name);
    return i < 0 ? NULL : r->bind.v[i].formula;
}

/* ---- lists ---- */

/* The one in that place of a list, or how many there are with -1. */
static int nth(const Spot *o, ThingKind list, int at, u32 *id)
{
    const Canvas *c = o->c;
    int n = 0;
    switch (list) {
    case T_CANVASES: n = o->p->canvas.n; if (at >= 0 && at < n) *id = o->p->canvas.v[at]->id; return n;
    case T_LAYERS: n = c->layer.n; if (at >= 0 && at < n) *id = c->layer.v[at].id; return n;
    case T_RELATIONS: n = c->relation.n; if (at >= 0 && at < n) *id = c->relation.v[at].id; return n;
    case T_GROUPS: n = c->group.n; if (at >= 0 && at < n) *id = c->group.v[at].id; return n;
    case T_EFFECTS: n = o->l->fx ? o->l->fx->n : 0; if (at >= 0 && at < n) *id = o->l->fx->v[at].id; return n;
    case T_LETTERS: n = o->l->origin ? o->l->origin->forms : 0; if (at >= 0 && at < n) *id = o->l->origin->form[at].f->id; return n;
    case T_NODES: {              /* of a letter, or of a layer that is a drawing */
        const Form *f = o->form ? o->form : o->l ? origin_drawn(o->l->origin) : NULL;
        n = f ? f->nodes : 0;
        if (at >= 0 && at < n) *id = f->node[at].id;
        return n;
    }
    case T_GUIDES:              /* as they are seen in the list, from the top */
        for (int i = 0; i < c->tree.n; i++) {
            if (c->tree.v[i].kind != NEST_GUIDE || (o->kind == T_LAYER && c->tree.v[i].up != o->l->id)) continue;
            if (n++ == at) *id = c->tree.v[i].id;
        }
        return n;
    default: return -1;
    }
}

static ThingKind inside(ThingKind list) { return (ThingKind)(list - T_CANVASES + T_CANVAS); }

static double count(Script *s, Thing t)
{
    Spot o;
    return t.kind < T_CANVASES || t.kind >= T_WEIGHT || !host_spot(s, t, &o) ? -1 : nth(&o, (ThingKind)t.kind, -1, NULL);
}

static const char *name_of(const Spot *o)
{
    static const char *const fx[FX_KINDS] = { "blur", "halo", "color", "levels" };
    switch (o->kind) {
    case T_PROJECT: return o->p->name;
    case T_CANVAS: return o->c->name;
    case T_LAYER: return o->l->name;
    case T_GUIDE: return o->g->name;
    case T_GROUP: return o->group->name;
    case T_EFFECT: return fx[o->fx->kind];
    case T_LETTER: return o->form->name;
    default: return "";
    }
}

/* Its place in the list, from a number or a name; how many there are when it is one more. */
static bool place_in(Script *s, const Spot *o, ThingKind list, const Value *index, int *at, u32 *id)
{
    int n = nth(o, list, -1, NULL);
    Spot e;
    if (index->kind == V_TEXT) {
        for (*at = 0; *at < n; ++*at) { nth(o, list, *at, id); if (host_find(o->p, *id, &e) && !strcmp(name_of(&e), index->as.s)) return true; }
        return script_fail(s, "script.no.name", index->as.s);
    }
    double k;
    char what[32];
    if (!script_number(s, index, "[]", &k)) return false;
    if (k < 0) k += n;
    snprintf(what, sizeof what, "%g", index->as.n);
    if (k < 0 || k > n || k != floor(k)) return script_fail(s, "script.index", what);
    *at = (int)k;
    if (*at < n) nth(o, list, *at, id);
    return true;
}

static bool at(Script *s, Thing t, const Value *index, Value *out)
{
    Spot o;
    int k;
    u32 id = 0;
    if (t.kind < T_CANVASES || t.kind >= T_WEIGHT) return script_fail(s, "script.not.list", "");
    if (!host_spot(s, t, &o) || !place_in(s, &o, (ThingKind)t.kind, index, &k, &id)) return false;
    if (!id) { char what[32]; snprintf(what, sizeof what, "%d", k); return script_fail(s, "script.index", what); }
    *out = v_thing((int)inside((ThingKind)t.kind), id, 0);
    return true;
}

/* It goes to that place, before the one that is there. */
static bool put(Script *s, Thing t, const Value *index, const Value *v)
{
    Spot o, w;
    int k;
    u32 before = 0;
    if (t.kind < T_CANVASES || t.kind >= T_WEIGHT) return script_fail(s, "script.not.list", "");
    if (v->kind != V_THING || v->as.thing.kind != (int)inside((ThingKind)t.kind)) return script_fail(s, "script.need.thing", "[]");
    if (!host_spot(s, t, &o) || !host_spot(s, v->as.thing, &w) || !place_in(s, &o, (ThingKind)t.kind, index, &k, &before)) return false;
    if (t.kind == T_LAYERS || t.kind == T_CANVASES) {
        Value place = v_number(imin(k, nth(&o, (ThingKind)t.kind, -1, NULL) - 1));
        return prop_set(s, v->as.thing, "index", &place);
    }
    if (w.c != o.c || (t.kind != T_GUIDES)) return script_fail(s, "script.need.thing", "[]");
    if (before == v->as.thing.id) return true;
    return host_edit(s, (Edit){ .kind = EDIT_NODE_MOVE, .canvas = o.c->id, .node = v->as.thing.id, .up = o.kind == T_LAYER ? o.l->id : 0, .before = before }, false);
}

/* ---- the variables of the project ---- */

static u32 new_id(Script *s) { (void)s; return doc_new_id(); }

static bool shared(Script *s, int i, u32 *id, const char **name, const char **formula)
{
    (void)s;
    const Rules *r = run_project() ? run_project()->rules : NULL;
    if (!r || i >= r->param.n) return false;
    *id = r->param.v[i].id;
    *name = r->param.v[i].name;
    *formula = r->param.v[i].formula;
    return true;
}

static void share(Script *s, u32 id, const char *name, const char *formula)
{
    if (!run_project()) return;
    const Rules *old = run_project()->rules;
    int i = rules_param(old, id);
    if (i < 0 ? !formula : formula && !strcmp(old->param.v[i].formula, formula) && !strcmp(old->param.v[i].name, name)) return;
    Rules *r = rules_new(old);
    rules_put_param(r, id, name, formula);
    run_rules(r);
    host_of(s)->dirty = true;
}

typedef struct { u32 id; const char *by; bool found; } Look;
static bool look(u32 id, void *user, StrBuf *o)
{
    Look *l = user;
    bool it = id == l->id;
    l->found |= it;
    if (it && l->by) sb_printf(o, "(%s)", l->by); else sb_printf(o, "@%u", id);
    return true;
}

static bool uses(Script *s, u32 id)
{
    (void)s;
    const Rules *r = run_project() ? run_project()->rules : NULL;
    Look l = { id, NULL, false };
    for (int i = 0; r && i < r->bind.n && !l.found; i++) {
        StrBuf o = { 0 };
        script_rename(r->bind.v[i].formula, look, &l, &o);
        sb_free(&o);
    }
    return l.found;
}

static void replace(Script *s, u32 id, const char *formula)
{
    const Rules *old = run_project() ? run_project()->rules : NULL;
    if (!old) return;
    Rules *r = rules_new(old);
    for (int i = 0; i < old->bind.n; i++) {
        Look l = { id, formula, false };
        StrBuf o = { 0 };
        script_rename(old->bind.v[i].formula, look, &l, &o);
        if (l.found) rules_put_bind(r, old->bind.v[i].id, old->bind.v[i].prop, o.s);
        sb_free(&o);
    }
    run_rules(r);
    host_of(s)->dirty = true;
}

/* ---- as somebody would write it ---- */

static void quoted(const char *name, StrBuf *o)
{
    sb_puts(o, "\"");
    for (; *name; name++) { if (*name == '"' || *name == '\\') sb_puts(o, "\\"); sb_add(o, name, 1); }
    sb_puts(o, "\"");
}

bool host_name(const Project *p, u32 id, StrBuf *o)
{
    Spot w, e;
    u32 other = 0;
    int i = p ? rules_param(p->rules, id) : -1;
    if (i >= 0) { sb_puts(o, p->rules->param.v[i].name); return true; }
    if (!host_find(p, id, &w)) return false;
    if (w.kind == T_PROJECT) { sb_puts(o, "doc.project"); return true; }
    if (w.kind == T_CANVAS && w.canvas == p->active) { sb_puts(o, "doc"); return true; }
    ThingKind list = (ThingKind)(w.kind - T_CANVAS + T_CANVASES);
    static const char *const names[] = { "canvases", "layers", "guides", "groups", "relations", "effects", "letters", "nodes" };
    u32 of = w.kind == T_NODE ? w.form == origin_drawn(w.l->origin) ? w.l->id : w.form->id : w.kind == T_EFFECT || w.kind == T_LETTER ? w.l->id : w.kind == T_CANVAS ? p->canvas.v[p->active]->id : w.c->id;
    if (!host_name(p, of, o) || !host_find(p, of, &e)) return false;
    sb_printf(o, ".%s[", names[list - T_CANVASES]);
    /* by its name when it is the first one with it */
    const char *name = name_of(&w);
    int n = nth(&e, list, -1, NULL), at_ = 0, first = -1;
    for (int k = 0; k < n; k++) {
        Spot q;
        nth(&e, list, k, &other);
        if (other == id) at_ = k;
        if (first < 0 && *name && host_find(p, other, &q) && !strcmp(name_of(&q), name)) first = k;
    }
    if (*name && first == at_) quoted(name, o); else sb_printf(o, "%d", at_);
    sb_puts(o, "]");
    return true;
}

static void say(Script *s, Thing t, StrBuf *o)
{
    static const char *const lists[] = { "canvases", "layers", "guides", "groups", "relations", "effects", "letters", "nodes" };
    if (t.kind >= T_CANVASES) { sb_printf(o, "%s (%d)", lists[t.kind - T_CANVASES], (int)count(s, t)); return; }
    if (!host_name(run_project(), t.id, o)) sb_puts(o, "none");
}

static bool shown(u32 id, void *user, StrBuf *o) { if (!host_name(user, id, o)) sb_puts(o, "none"); return true; }

int host_dimension(const Project *p, u32 id)
{
    Spot o;
    return host_find(p, id, &o) && o.kind == T_RELATION && o.canvas == p->active ? o.at + 1 : 0;
}

void host_show(const Project *p, const char *formula, StrBuf *o)
{
    StrBuf t = { 0 };                   /* d1 is how the value of a relation is called */
    for (const char *s = formula; *s;) {
        char *end;
        int d = *s == '@' ? host_dimension(p, (u32)strtoul(s + 1, &end, 10)) : 0;
        char next = d && !strncmp(end, ".value", 6) ? end[6] : '_';
        if (next == '_' || (next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') || (next >= '0' && next <= '9')) { sb_add(&t, s++, 1); continue; }
        sb_printf(&t, "d%d", d);
        s = end + 6;
    }
    script_rename(t.n ? t.s : "", shown, (void *)p, o);
    sb_free(&t);
}

/* ---- running ---- */

static ScriptHost host = { NULL, by_name, by_id, get, set, formula_of, count, at, put, make_call, say, new_id, shared, share, uses, replace };

bool host_run(ScriptEnv *env, Host *h, const char *text, StrBuf *out, ScriptError *e, const volatile bool *stop)
{
    ScriptHost own = host;
    own.user = h;
    own.end = host_settle;
    own.stands = stands;
    own.follows = follows;
    h->dirty = true;
    bool ok = script_run(env, &own, text, out, e, stop);
    looks_forget(h);
    return ok;
}

void host_free(Host *h)
{
    for (int i = 0; i < h->after.n; i++) mem_free(h->after.v[i]);
    vec_free(&h->after);
    looks_forget(h);
    mem_free(h->state);
    mem_free(h->tries);
    h->state = h->tries = NULL;
    h->states = 0;
    project_free(h->seen);
    h->seen = NULL;
}

/* Outside of a program each formula is on its own: one that cannot be worked out leaves things as they are. */
static bool follow(Script *s) { host_settle(s); return true; }

bool host_follow(void)
{
    Host h = { .dirty = true, .lenient = true };
    ScriptHost own = host;
    ScriptError e;
    const Project *was = run_project();
    own.user = &h;
    own.stands = stands;
    own.follows = follows;
    script_with(&own, follow, &e);
    bool other = run_project() != was;
    host_free(&h);
    return other;
}
