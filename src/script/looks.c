/* doc.weight, doc.lines and doc.colors: what the composition measures, for the programs. */
#include "analysis/study.h"
#include "script/host.h"

#define IS(s) (!strcmp(name, s))
#define NUMBER(n) do { *out = v_number(n); return true; } while (0)

/* The canvas it was made of is held, so that no other one can be in its place. */
static const Study *study(Host *h, u32 canvas)
{
    run_dress();
    const Project *p = run_project();
    int i = project_find(p, canvas);
    if (i < 0) return NULL;
    if (h->looked && h->looked_at < h->looked->canvas.n && h->looked->canvas.v[h->looked_at] == p->canvas.v[i] && h->looked->aspect == p->aspect && h->looked->mode == p->mode && h->looked->print == p->print) return h->study;
    looks_forget(h);
    h->looked = project_ref((Project *)p);
    h->looked_at = i;
    return h->study = study_new(p, p->canvas.v[i]);
}

void looks_forget(Host *h)
{
    study_free(h->study);
    if (h->looked) project_free(h->looked);
    h->study = NULL;
    h->looked = NULL;
}

static void pair(Script *s, Value *out, double a, double b)
{
    Value v = v_list(script_arena(s));
    v_push(&v, v_number(a));
    v_push(&v, v_number(b));
    v_push(out, v);
}

static bool get_weight(const Weight *w, const Canvas *c, const char *name, Value *out)
{
    if (IS("x")) NUMBER(w->x * c->w);
    if (IS("y")) NUMBER(w->y * c->h);
    if (IS("lean_x")) NUMBER(w->lean_x * 100);
    if (IS("lean_y")) NUMBER(w->lean_y * 100);
    if (IS("left")) NUMBER(w->left * 100);
    if (IS("right")) NUMBER((1 - w->left) * 100);
    if (IS("top")) NUMBER(w->top * 100);
    if (IS("bottom")) NUMBER((1 - w->top) * 100);
    if (IS("spread")) NUMBER(w->spread * 100);
    return false;
}

static bool get_lines(Script *s, const Lines *l, const Canvas *c, const char *name, Value *out)
{
    if (IS("calm")) NUMBER(l->way[FLOW_CALM] * 100);
    if (IS("firm")) NUMBER(l->way[FLOW_FIRM] * 100);
    if (IS("dynamic")) NUMBER(l->way[FLOW_DYNAMIC] * 100);
    if (IS("order")) NUMBER(l->order * 100);
    if (IS("count")) NUMBER(l->v.n);
    if (IS("main")) {
        *out = v_list(script_arena(s));
        for (int i = 0; i < l->mains; i++) pair(s, out, l->main[i].angle, l->main[i].part * 100);
        return true;
    }
    if (IS("meet")) {
        *out = v_none();
        if (!l->meet) return true;
        *out = v_list(script_arena(s));
        v_push(out, v_number(l->x * c->w));
        v_push(out, v_number(l->y * c->h));
        return true;
    }
    return false;
}

static bool get_colors(Script *s, const Colors *o, const char *name, Value *out)
{
    Arena *a = script_arena(s);
    if (IS("harmony")) { *out = o->hues ? v_text(a, harmony_ids[o->harmony]) : v_none(); return true; }
    if (IS("fit")) NUMBER(o->fit * 100);
    if (IS("inside")) NUMBER(o->inside * 100);
    if (IS("dark")) NUMBER(o->dark * 100);
    if (IS("light")) NUMBER(o->light * 100);
    if (IS("warm")) NUMBER(o->warm * 100);
    bool palette = IS("palette"), areas = IS("areas"), pulls = IS("pulls"), roles = IS("roles"), better = IS("better");
    if (!palette && !areas && !pulls && !roles && !better) return false;
    *out = v_list(a);
    for (int i = 0; i < o->n; i++) {
        const Tone *t = &o->tone[i];
        v_push(out, palette ? v_color(t->rgb) : better ? v_color(t->better) : roles ? v_text(a, role_ids[t->role]) : v_number((areas ? t->area : t->pull) * 100));
    }
    return true;
}

bool look_get(Script *s, Thing t, const char *name, Value *out)
{
    const Study *o = study(host_of(s), t.id);
    if (!o) return script_fail(s, "script.gone", "");
    const Canvas *c = run_project()->canvas.v[project_find(run_project(), t.id)];
    return t.kind == T_WEIGHT ? get_weight(&o->weight, c, name, out) : t.kind == T_LINES ? get_lines(s, &o->lines, c, name, out) : get_colors(s, &o->colors, name, out);
}
