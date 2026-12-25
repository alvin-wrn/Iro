#include "doc/rules.h"
#include "core/str.h"
#include "platform/win.h"

Rules *rules_new(const Rules *like)
{
    Rules *r = mem_alloc(sizeof *r);
    r->refs = 1;
    for (int i = 0; like && i < like->param.n; i++) { Param p = like->param.v[i]; p.formula = mem_strdup(p.formula); vec_push(&r->param, p); }
    for (int i = 0; like && i < like->bind.n; i++) { Bind b = like->bind.v[i]; b.formula = mem_strdup(b.formula); vec_push(&r->bind, b); }
    return r;
}

Rules *rules_ref(Rules *r) { if (r) InterlockedIncrement(&r->refs); return r; }

void rules_free(Rules *r)
{
    if (!r || InterlockedDecrement(&r->refs)) return;
    for (int i = 0; i < r->param.n; i++) mem_free(r->param.v[i].formula);
    for (int i = 0; i < r->bind.n; i++) mem_free(r->bind.v[i].formula);
    vec_free(&r->param);
    vec_free(&r->bind);
    mem_free(r);
}

int rules_param(const Rules *r, u32 id)
{
    for (int i = 0; r && i < r->param.n; i++) if (r->param.v[i].id == id) return i;
    return -1;
}

int rules_named(const Rules *r, const char *name)
{
    for (int i = 0; r && i < r->param.n; i++) if (!strcmp(r->param.v[i].name, name)) return i;
    return -1;
}

int rules_bind(const Rules *r, u32 id, const char *prop)
{
    for (int i = 0; r && i < r->bind.n; i++) if (r->bind.v[i].id == id && !strcmp(r->bind.v[i].prop, prop)) return i;
    return -1;
}

void rules_put_param(Rules *r, u32 id, const char *name, const char *formula)
{
    int i = rules_param(r, id);
    if (!formula) { if (i >= 0) { mem_free(r->param.v[i].formula); vec_remove(&r->param, i); } return; }
    if (i < 0) { vec_push(&r->param, ((Param){ .id = id })); i = r->param.n - 1; }
    str_copy(r->param.v[i].name, sizeof r->param.v[i].name, name);
    char *f = mem_strdup(formula);
    mem_free(r->param.v[i].formula);
    r->param.v[i].formula = f;
}

void rules_put_bind(Rules *r, u32 id, const char *prop, const char *formula)
{
    int i = rules_bind(r, id, prop);
    if (!formula) { if (i >= 0) { mem_free(r->bind.v[i].formula); vec_remove(&r->bind, i); } return; }
    if (i < 0) {
        vec_push(&r->bind, ((Bind){ .id = id, .value = NAN, .came = NAN }));
        i = r->bind.n - 1;
        str_copy(r->bind.v[i].prop, sizeof r->bind.v[i].prop, prop);
    }
    char *f = mem_strdup(formula);
    mem_free(r->bind.v[i].formula);
    r->bind.v[i].formula = f;
    r->bind.v[i].value = r->bind.v[i].came = NAN;
}
