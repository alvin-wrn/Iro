/* Which formulas may be worth something else after a change: those that speak of what is not
   as it was, and nothing more, so that a program over hundreds of layers does not work all of
   them out at each step. What changed is seen by comparing the project with the one of the
   last time, whoever changed it. */
#include "script/host.h"
#include <stdlib.h>

typedef VEC(u32) Ids;

static int by_number(const void *a, const void *b) { u32 x = *(const u32 *)a, y = *(const u32 *)b; return x < y ? -1 : x > y; }
static bool has(const Ids *s, u32 id) { return s->n && bsearch(&id, s->v, (size_t)s->n, sizeof id, by_number); }
static void sorted(Ids *s) { if (s->n) qsort(s->v, (size_t)s->n, sizeof *s->v, by_number); }

/* ---- what is not as it was ---- */

static void compare_nodes(const Form *was, const Form *f, Ids *o)
{
    for (int k = 0; was != f && k < f->nodes; k++) {
        bool there = was && k < was->nodes && was->node[k].id == f->node[k].id;
        if (!there || memcmp(was->node[k].p, f->node[k].p, sizeof f->node[k].p)) vec_push(o, f->node[k].id);
    }
}

static void compare_letters(const Origin *a, const Origin *b, Ids *o)
{
    for (int i = 0; b && i < b->forms; i++) {
        const Form *f = b->form[i].f, *was = NULL;
        bool all = false;
        for (int k = 0; a && k < a->forms; k++) if (a->form[k].f->id == f->id) { was = a->form[k].f; all = a->form[k].all; }
        if (was == f && all == b->form[i].all) continue;
        vec_push(o, f->id);
        compare_nodes(was, f, o);
    }
    if (b && b->rail && b->kind == ORIGIN_TEXT) compare_nodes(a && a->kind == ORIGIN_TEXT ? a->rail : NULL, b->rail, o);
}

static void compare_layers(const Canvas *a, const Canvas *b, Ids *o)
{
    for (int i = 0, k = 0; i < b->layer.n; i++) {
        const Layer *l = &b->layer.v[i];
        int q = k;
        while (q < a->layer.n && a->layer.v[q].id != l->id) q++;
        if (q == a->layer.n) for (q = 0; q < a->layer.n && a->layer.v[q].id != l->id;) q++;
        if (q < a->layer.n) k = q + 1;
        if (q < a->layer.n && !memcmp(&a->layer.v[q], l, sizeof *l)) continue;
        vec_push(o, l->id);
        compare_letters(q < a->layer.n ? a->layer.v[q].origin : NULL, l->origin, o);
        for (int f = 0; l->fx && f < l->fx->n; f++) vec_push(o, l->fx->v[f].id);
        for (int m = 0; m < b->layer.n; m++) if (b->layer.v[m].live.of == l->id) vec_push(o, b->layer.v[m].id);
    }
}

#define COMPARE(list) do { \
    for (int i = 0, k = 0; i < b->list.n; i++) { \
        int q = k; \
        while (q < a->list.n && a->list.v[q].id != b->list.v[i].id) q++; \
        if (q == a->list.n) for (q = 0; q < a->list.n && a->list.v[q].id != b->list.v[i].id;) q++; \
        if (q < a->list.n) k = q + 1; \
        if (q == a->list.n || memcmp(&a->list.v[q], &b->list.v[i], sizeof *b->list.v)) vec_push(o, b->list.v[i].id); \
    } } while (0)

static void compare_canvas(const Canvas *a, const Canvas *b, Ids *o)
{
    if (a->w != b->w || a->h != b->h || a->paper != b->paper || a->active != b->active || a->selected != b->selected || strcmp(a->name, b->name)) vec_push(o, b->id);
    compare_layers(a, b, o);
    COMPARE(guide);
    COMPARE(group);
    COMPARE(relation);
}

/* ---- what a formula speaks of ---- */

/* These are only of the thing itself; to know any other, one may have to look at others. */
static bool own(const char *s)
{
    static const char all[] = " x y width height name text size color opacity angle value radius sweep visible paper blend font style leading tracking wrap wrap_height valign flow columns fit curve frame slide rise fallbacks align scale dx dy mirror locked points path palette in_x in_y out_x out_y smooth advance letter all ";
    char w[24] = " ";
    size_t n = 0;
    while ((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= 'A' && s[n] <= 'Z') || (s[n] >= '0' && s[n] <= '9') || s[n] == '_') n++;
    if (!n || n > 20) return false;
    memcpy(w + 1, s, n);
    memcpy(w + n + 1, " ", 2);
    return strstr(all, w) != NULL;
}

static bool speaks(const Project *p, const char *formula, const Ids *of)
{
    for (const char *s = formula; (s = strchr(s, '@')) != NULL;) {
        char *end;
        u32 id = (u32)strtoul(s + 1, &end, 10);
        if (has(of, id) || !(*end == '.' ? own(end + 1) : rules_param(p->rules, id) >= 0)) return true;
        s = end;
    }
    return false;
}

/* ---- */

static bool same(const Bind *a, const Bind *b) { return a->id == b->id && !strcmp(a->prop, b->prop); }

/* The states go with their formulas; those that are new are to be worked out. True when there are any. */
static bool align(Host *h, const Rules *a, const Rules *b, Ids *o)
{
    int n = b ? b->bind.n : 0, k = 0;
    bool fresh = false;
    u8 *state = mem_alloc((size_t)n + 1), *tries = mem_alloc((size_t)n + 1);
    for (int i = 0; i < n; i++) {
        int q = k;
        while (a && q < a->bind.n && !same(&a->bind.v[q], &b->bind.v[i])) q++;
        bool there = a && q < a->bind.n;
        if (there) k = q + 1;
        if (there && q < h->states) { state[i] = h->state[q]; tries[i] = h->tries[q]; }
        if (there && !strcmp(a->bind.v[q].formula, b->bind.v[i].formula)) continue;
        state[i] = NOT_YET;
        vec_push(o, b->bind.v[i].id);
        fresh = true;
    }
    mem_free(h->state);
    mem_free(h->tries);
    h->state = state;
    h->tries = tries;
    h->states = n;
    for (int i = 0; b && i < b->param.n; i++) {
        int q = rules_param(a, b->param.v[i].id);
        if (q < 0 || strcmp(a->param.v[q].formula, b->param.v[i].formula)) vec_push(o, b->param.v[i].id);
    }
    return fresh;
}

static void look_again(Host *h, int i) { if (h->state[i] == DONE) h->state[i] = NOT_YET; }

void host_note(Host *h)
{
    Project *now = (Project *)run_project();
    Project *was = h->seen;
    if (now == was && !h->dirty) return;
    if (now) project_ref(now);
    h->seen = now;
    Ids of = { 0 };
    bool all = h->dirty || !was || !now, fresh = align(h, was ? was->rules : NULL, now ? now->rules : NULL, &of);
    h->dirty = false;
    const Rules *r = now ? now->rules : NULL;
    if (all) for (int i = 0; i < h->states; i++) look_again(h, i);
    else if (r) {
        if (was->active != now->active || was->dpi != now->dpi || was->aspect != now->aspect || was->unit != now->unit || was->mode != now->mode || strcmp(was->name, now->name)) vec_push(&of, now->id);
        for (int i = 0; i < now->canvas.n; i++) {
            int q = project_find(was, now->canvas.v[i]->id);
            if (q >= 0 && was->canvas.v[q] == now->canvas.v[i]) continue;
            if (q >= 0) compare_canvas(was->canvas.v[q], now->canvas.v[i], &of); else vec_push(&of, now->canvas.v[i]->id);
        }
        sorted(&of);
        for (bool more = true; more;) {                 /* parameters that follow others */
            more = false;
            for (int i = 0; i < r->param.n; i++) {
                if (has(&of, r->param.v[i].id) || !speaks(now, r->param.v[i].formula, &of)) continue;
                vec_push(&of, r->param.v[i].id);
                sorted(&of);
                more = true;
            }
        }
        /* a new formula may close a circle, though nothing is worth another thing yet: all that
           hangs from it is looked at again */
        for (bool more = true; more;) {
            more = false;
            for (int i = 0; i < h->states; i++) {
                const Bind *b = &r->bind.v[i];
                if (h->state[i] != DONE || !(has(&of, b->id) || speaks(now, b->formula, &of))) continue;
                h->state[i] = NOT_YET;
                if (!fresh || has(&of, b->id)) continue;
                vec_push(&of, b->id);
                sorted(&of);
                more = true;
            }
        }
    }
    vec_free(&of);
    project_free(was);
}
