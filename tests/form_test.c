/* Letters drawn by hand: their curves, who wears them, and that they go with the text everywhere. */
#include "doc/enlarge.h"
#include "doc/document.h"
#include "doc/edit.h"
#include "files/project_file.h"
#include "jobs/jobs.h"
#include "media/media.h"
#include "media/typeset.h"
#include "platform/win.h"
#include "test.h"

static void nothing(void) { }

static Origin *text(const char *s)
{
    Origin o = { .kind = ORIGIN_TEXT, .m = { 1, 0, 20, 0, 1, 120 }, .size = 100, .color = 0xFF000000 };
    strcpy(o.family, "Segoe UI");
    strcpy(o.style, "Regular");
    return origin_new(&o, s);
}

static bool alike(const Store *a, const Store *b, int most)
{
    int box[4], other[4];
    bool x = store_bounds(a, box), y = store_bounds(b, other);
    if (x != y) return false;
    int worst = 0;
    for (int ty = -1; ty < 4; ty++) for (int tx = -1; tx < 6; tx++) {
        const Block *p = store_get(a, tx, ty), *q = store_get(b, tx, ty);
        for (int i = 0; i < TILE * TILE; i++) { int d = (int)(p ? p->px[i] >> 24 : 0) - (int)(q ? q->px[i] >> 24 : 0); worst = imax(worst, abs(d)); }
    }
    if (worst > most) printf("  worst %d\n", worst);
    return worst <= most;
}

static double area(const Form *f)
{
    Path p = { 0 };
    double a = 0;
    path_reset(&p, .0002f);
    form_outline(f, &p);
    for (int i = 0; i < p.sub.n; i++) for (int k = 0; k < p.sub.v[i].n; k++) {
        Pt u = p.pt.v[p.sub.v[i].first + k], v = p.pt.v[p.sub.v[i].first + (k + 1) % p.sub.v[i].n];
        a += (u.x * v.y - v.x * u.y) / 2;
    }
    path_free(&p);
    return a;
}

static void curves(void)
{
    Form *f = form_new(NULL);
    form_add_circle(f, .5, -.5, .4);
    CHECK(f->nodes == 4 && f->loops == 1 && fabs(fabs(area(f)) - 3.14159265 * .16) < .001);
    CHECK(form_smooth(f, 0) && form_next(f, 3) == 0 && form_prev(f, 0) == 3);
    double was = area(f), t;
    u32 last = f->node[3].id;
    int at = form_split(f, 3, .3), node;
    CHECK(at == 4 && f->nodes == 5 && f->loop[0].n == 5 && fabs(area(f) - was) < 1e-4 && f->node[3].id == last && f->node[4].id != last && form_smooth(f, 4));
    CHECK(form_closest(f, .9, -.5, &node, &t) < 1e-3);
    CHECK(form_closest(f, .5, -.5, &node, &t) > .39);
    /* a smooth node stays so when one of its sides is dragged, unless it is asked not to */
    form_drag(f, 0, NODE_OUT, 1.2, -.2, false);
    CHECK(form_smooth(f, 0));
    form_drag(f, 0, NODE_OUT, 1.2, -.9, true);
    CHECK(!form_smooth(f, 0));
    form_set_smooth(f, 0, false);
    CHECK(f->node[0].p[NODE_IN][0] == f->node[0].p[NODE_AT][0]);
    /* written and read again */
    StrBuf d = { 0 };
    form_write(f, &d);
    Form *g = form_read(d.s);
    CHECK(g && g->nodes == f->nodes && g->loops == 1 && fabs(area(g) - area(f)) < 1e-4);
    sb_free(&d);
    form_free(g);
    g = form_read("<svg><path id='a' d='M0 0h1v-1h-1z'/><path fill=\"none\" d=\"M.2-.2a.1 .1 0 1 0 .2 0a.1 .1 0 1 0-.2 0z\"/></svg>");
    CHECK(g && g->loops == 2 && g->loop[0].n == 4 && fabs(fabs(area(g)) - 1) < .04);
    u8 gone[64] = { 1, 1, 1 };
    form_drop(g, gone);
    CHECK(g->loops == 1 && g->loop[0].first == 0);
    form_free(g);
    CHECK(!form_read("") && !form_read("hello") && !form_read("M0 0"));
    form_free(f);
}

static void who(void)
{
    /* o is at 0, 2, 5 ("\xC3\xB1" takes two) */
    Origin *o = text("oxo\xC3\xB1o"), *n;
    Form *f = form_new(NULL), *g = form_new(NULL);
    f->cp = g->cp = 'o';
    form_add_circle(f, .3, -.3, .2);
    n = origin_with(o, f, true); origin_free(o); o = n;
    CHECK(origin_form(o, 0, 'o') == f && origin_form(o, 5, 'o') == f && !origin_form(o, 1, 'x'));
    n = origin_with(o, g, false); origin_free(o); o = n;
    n = origin_pick(o, 2, 0); origin_free(o); o = n;
    n = origin_pick(o, 5, g->id); origin_free(o); o = n;
    CHECK(origin_form(o, 0, 'o') == f && !origin_form(o, 2, 'o') && origin_form(o, 5, 'o') == g && o->picks == 2);
    n = origin_pick(o, 1, f->id);
    CHECK(n->picks == 2);                       /* it is not for an x */
    origin_free(n);
    /* they go with their letters */
    n = origin_saying(o, "Hi oxo\xC3\xB1o!");
    CHECK(origin_form(n, 3, 'o') == f && !origin_form(n, 5, 'o') && origin_form(n, 8, 'o') == g);
    origin_free(n);
    n = origin_saying(o, "ox\xC3\xB1o");
    CHECK(origin_form(n, 0, 'o') == f && origin_form(n, 4, 'o') == g && n->picks == 1);
    origin_free(n);
    /* a copy is of others */
    n = origin_renew(o);
    CHECK(n->form[0].f->id != f->id && n->form[0].f->node[0].id != f->node[0].id && origin_form(n, 5, 'o')->id == n->form[1].f->id && !origin_form(n, 2, 'o'));
    origin_free(n);
    n = origin_all(o, 'o', g->id);
    CHECK(!n->picks && origin_form(n, 0, 'o') == g && origin_form(n, 2, 'o') == g);
    origin_free(n);
    n = origin_without(o, g->id);
    CHECK(n->forms == 1 && origin_form(n, 5, 'o') == f && !origin_form(n, 2, 'o'));
    origin_free(n);
    origin_free(o);
    form_free(f);
    form_free(g);
}

static Project *with(const Project *p, Edit e, bool *undoable)
{
    const char *no = NULL;
    Project *n = edit_apply(p, &e, NULL, undoable, &no);
    CHECK(n && !no);
    Edit *own = mem_alloc(sizeof *own);
    *own = e;
    edit_free(own);
    return n;
}

static void drawing(void)
{
    Project *p = project_new("p", CM_RGB, PRINT_COATED, 72, UNIT_PX), *q;
    project_add(p, canvas_make("c", 900, 400, 0, "l"), 0);
    bool undo;
    u32 id = doc_new_id(), letter = doc_new_id();
    p = with(p, (Edit){ .kind = EDIT_LAYER_ORIGIN, .layer = id, .a = 1, .origin = text("OlOa") }, &undo);
    const Layer *plain = canvas_layer(p->canvas.v[0]);
    /* drawn by hand, and as the font has it, it looks the same */
    q = with(p, (Edit){ .kind = EDIT_LETTER_NEW, .layer = id, .a = 'O', .b = 2, .node = letter }, &undo);
    const Layer *own = canvas_layer(q->canvas.v[0]);
    CHECK(undo && own->origin->forms == 1 && own->origin->form[0].all && !strcmp(own->origin->form[0].f->name, "O") && own->origin->form[0].f->nodes >= 8);
    CHECK(alike(plain->store, own->store, 6));
    /* a node of it is moved, and one goes back to the font */
    Form *f = form_new(own->origin->form[0].f);
    form_drag(f, 0, NODE_AT, f->node[0].p[1][0] + .3, f->node[0].p[1][1], false);
    q = with(q, (Edit){ .kind = EDIT_LETTER_PUT, .layer = id, .form = f }, &undo);
    CHECK(!alike(plain->store, canvas_layer(q->canvas.v[0])->store, 6));
    u32 *ids = mem_alloc(2 * sizeof *ids);
    ids[0] = 0; ids[1] = 2;
    Project *back = with(q, (Edit){ .kind = EDIT_LETTER_PICK, .layer = id, .ids = ids, .nids = 2 }, &undo);
    CHECK(alike(plain->store, canvas_layer(back->canvas.v[0])->store, 0));
    /* wider: all that follows it moves */
    f = form_new(canvas_layer(q->canvas.v[0])->origin->form[0].f);
    f->advance += 1;
    Project *wide = with(q, (Edit){ .kind = EDIT_LETTER_PUT, .layer = id, .form = f }, &undo);
    int a[4], b[4];
    CHECK(store_bounds(canvas_layer(q->canvas.v[0])->store, a) && store_bounds(canvas_layer(wide->canvas.v[0])->store, b) && abs(b[2] - a[2] - 200) <= 1);
    /* a copy of the layer has its own */
    Project *two = with(q, (Edit){ .kind = EDIT_LAYER_COPY, .layer = id, .text = " copy" }, &undo);
    const Layer *copy = canvas_layer(two->canvas.v[0]);
    CHECK(copy->id != id && copy->origin->form[0].f->id != letter);
    /* to a file and back, with a formula of a node */
    f = canvas_layer(q->canvas.v[0])->origin->form[0].f;
    Rules *r = rules_new(NULL);
    char s[64];
    snprintf(s, sizeof s, "@%u.x + 1", f->node[1].id);
    rules_put_bind(r, f->node[2].id, "out_x", s);
    rules_free(q->rules);
    q->rules = r;
    ids = mem_alloc(sizeof *ids);
    ids[0] = 2;
    q = with(q, (Edit){ .kind = EDIT_LETTER_PICK, .layer = id, .ids = ids, .nids = 1 }, &undo);
    const char *why = NULL;
    int missing = 0;
    CHECK(project_save(q, "form_test.iro", &missing));
    Project *read = project_load("form_test.iro", &why);
    CHECK(read != NULL);
    if (read) {
        const Origin *x = canvas_layer(q->canvas.v[0])->origin, *y = canvas_layer(read->canvas.v[0])->origin;
        for (int k = 0; k < x->form[0].f->nodes; k++) CHECK(fabs(x->form[0].f->node[k].p[1][0] - y->form[0].f->node[k].p[1][0]) < 1e-6);
        CHECK(y->forms == 1 && x->form[0].f->nodes == y->form[0].f->nodes && x->form[0].f->loops == y->form[0].f->loops && y->form[0].all && y->picks == 1 && y->pick[0].at == 2 && !y->pick[0].form && !strcmp(y->form[0].f->name, "O"));
        CHECK(read->rules && read->rules->bind.n == 1 && read->rules->bind.v[0].id == y->form[0].f->node[2].id);
        snprintf(s, sizeof s, "@%u.x + 1", y->form[0].f->node[1].id);
        CHECK(read->rules && !strcmp(read->rules->bind.v[0].formula, s));
        project_free(read);
    }
    DeleteFileA("form_test.iro");
    /* four times as big, it is drawn again and not stretched */
    Origin big = *canvas_layer(q->canvas.v[0])->origin;
    for (int i = 0; i < 6; i++) big.m[i] *= 2;
    Store *all = letters_draw(q, &big, 8, 4), *part = letters_part(q, &big, (const int[4]){ 0, 0, 1800, 800 });
    CHECK(alike(all, part, 0));
    store_free(all);
    store_free(part);
    project_free(back); project_free(wide); project_free(two); project_free(q); project_free(p);
}

int main(void)
{
    jobs_start(nothing);
    curves();
    who();
    drawing();
    jobs_stop();
    return REPORT("form");
}
