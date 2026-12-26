#include "files/rules_json.h"
#include "script/host.h"

typedef struct { const Project *p; VEC(u32) id; bool good; } Table;

static int place(Table *t, u32 id)
{
    for (int i = 0; i < t->id.n; i++) if (t->id.v[i] == id) return i + 1;
    vec_push(&t->id, id);
    return t->id.n;
}

/* In the file they go by kinds: straight ones, other lines and arcs, and curves. */
static int guide_kind(const Guide *g) { double at; return guide_axis(g, &at) ? 0 : g->shape == GUIDE_CURVE ? 2 : 1; }
static int guide_place(const Canvas *c, int at)
{
    int n = 0, kind = guide_kind(&c->guide.v[at]);
    for (int i = 0; i < c->guide.n; i++) { int k = guide_kind(&c->guide.v[i]); n += k < kind || (k == kind && i < at); }
    return n;
}

static bool to_file(u32 id, void *user, StrBuf *o) { sb_printf(o, "@%d", place(user, id)); return true; }

static void one(JsonOut *w, Table *t, const char *formula)
{
    StrBuf f = { 0 };
    script_rename(formula, to_file, t, &f);
    jw_str(w, "formula", f.s);
    sb_free(&f);
    jw_end(w, '}');
}

void rules_write(JsonOut *w, const Project *p)
{
    Table t = { .p = p };
    const Rules *r = p->rules;
    if (!r || (!r->param.n && !r->bind.n)) return;
    jw_begin(w, "formulas", '{');
    jw_begin(w, "variables", '[');
    for (int i = 0; i < r->param.n; i++) {
        jw_begin(w, NULL, '{');
        jw_num(w, "thing", place(&t, r->param.v[i].id));
        jw_str(w, "name", r->param.v[i].name);
        one(w, &t, r->param.v[i].formula);
    }
    jw_end(w, ']');
    jw_begin(w, "properties", '[');
    for (int i = 0; i < r->bind.n; i++) {
        jw_begin(w, NULL, '{');
        jw_num(w, "thing", place(&t, r->bind.v[i].id));
        jw_str(w, "name", r->bind.v[i].prop);
        if (isfinite(r->bind.v[i].value)) { jw_num(w, "value", r->bind.v[i].value); jw_num(w, "came", r->bind.v[i].came); }
        one(w, &t, r->bind.v[i].formula);
    }
    jw_end(w, ']');
    jw_begin(w, "things", '[');
    for (int i = 0; i < t.id.n; i++) {
        static const char *const kinds[] = { "none", "project", "canvas", "layer", "guide", "group", "relation", "effect", "letter", "node" };
        Spot s;
        bool there = host_find(p, t.id.v[i], &s);
        jw_begin(w, NULL, '{');
        jw_str(w, "is", !there && rules_param(r, t.id.v[i]) >= 0 ? "variable" : kinds[there ? s.kind : 0]);
        if (there && s.kind > T_PROJECT) jw_num(w, "canvas", s.canvas);
        if (there && s.kind > T_CANVAS) jw_num(w, "at", s.kind == T_GUIDE ? guide_place(s.c, s.at) : s.at);
        if (there && (s.kind == T_EFFECT || s.kind == T_LETTER || s.kind == T_NODE)) jw_num(w, "layer", s.of);
        if (there && s.kind == T_NODE) for (int k = 0; k < s.l->origin->forms; k++) if (s.l->origin->form[k].f == s.form) jw_num(w, "letter", k);
        /* they are read in the order of the tree */
        if (there && s.kind == T_GROUP) {
            int n = 0;
            for (int k = 0; k < s.c->tree.n && s.c->tree.v[k].id != s.group->id; k++) n += s.c->tree.v[k].kind == NEST_GROUP;
            jw_num(w, "group", n);
        }
        jw_end(w, '}');
    }
    jw_end(w, ']');
    jw_end(w, '}');
    vec_free(&t.id);
}

static bool from_file(u32 at, void *user, StrBuf *o)
{
    Table *t = user;
    u32 id = at && at <= (u32)t->id.n ? t->id.v[at - 1] : 0;
    sb_printf(o, "@%u", id);
    return id != 0;
}

static u32 find(const Json *j, const Project *p)
{
    const char *is = json_str(j, "is", "");
    double ci = json_num(j, "canvas", -1), at = json_num(j, "at", -1);
    if (!strcmp(is, "variable")) return doc_new_id();
    if (!strcmp(is, "project")) return p->id;
    if (!(ci >= 0 && ci < p->canvas.n)) return 0;
    const Canvas *c = p->canvas.v[(int)ci];
    if (!strcmp(is, "canvas")) return c->id;
    if (!(at >= 0 && at < 1e6)) return 0;
    int k = (int)at;
    if (!strcmp(is, "layer")) return k < c->layer.n ? c->layer.v[k].id : 0;
    if (!strcmp(is, "guide")) return k < c->guide.n ? c->guide.v[k].id : 0;
    if (!strcmp(is, "relation")) return k < c->relation.n ? c->relation.v[k].id : 0;
    if (!strcmp(is, "effect")) {
        double l = json_num(j, "layer", -1);
        const Effects *e = l >= 0 && l < c->layer.n ? c->layer.v[(int)l].fx : NULL;
        return e && k < e->n ? e->v[k].id : 0;
    }
    if (!strcmp(is, "letter") || !strcmp(is, "node")) {
        double l = json_num(j, "layer", -1), of = *is == 'l' ? at : json_num(j, "letter", -1);
        const Origin *o = l >= 0 && l < c->layer.n ? c->layer.v[(int)l].origin : NULL;
        const Form *f = o && of >= 0 && of < o->forms ? o->form[(int)of].f : *is == 'n' && of < 0 && o && o->kind == ORIGIN_TEXT ? origin_drawn(o) : NULL;       /* one of no letter is of the curve of the text */
        return !f ? 0 : *is == 'l' ? f->id : k < f->nodes ? f->node[k].id : 0;
    }
    if (!strcmp(is, "group")) {
        double n = json_num(j, "group", -1);
        for (int i = 0; i < c->tree.n; i++) if (c->tree.v[i].kind == NEST_GROUP && n-- == 0) return c->tree.v[i].id;
    }
    return 0;
}

void rules_read(const Json *j, Project *p)
{
    const Json *f = json_get(j, "formulas");
    if (!f) return;
    Table t = { .p = p };
    Rules *r = rules_new(NULL);
    json_each(k, json_get(f, "things")) vec_push(&t.id, find(k, p));
    for (int pass = 0; pass < 2; pass++)
        json_each(k, json_get(f, pass ? "properties" : "variables")) {
            double at = json_num(k, "thing", 0);
            u32 id = at >= 1 && at <= t.id.n ? t.id.v[(int)at - 1] : 0;
            const char *name = json_str(k, "name", "");
            StrBuf o = { 0 };
            bool good = script_rename(json_str(k, "formula", ""), from_file, &t, &o) && id && *name && o.n;
            if (good && pass) {
                rules_put_bind(r, id, name, o.s);
                int b = rules_bind(r, id, name);
                r->bind.v[b].value = json_num(k, "value", NAN);
                r->bind.v[b].came = json_num(k, "came", NAN);
            }
            else if (good) rules_put_param(r, id, name, o.s);
            sb_free(&o);
        }
    vec_free(&t.id);
    rules_free(p->rules);
    p->rules = r;
}
