#include "doc/effects.h"
#include "platform/win.h"

const FxInfo fx_info[FX_KINDS] = {
    { "blur", 1, 0, { { "radius", 0, 500, 8, 3, " px" } }, { 0 } },
    { "shadow", 5, 1, { { "distance", 0, 1000, 12, 3, " px" }, { "angle", -180, 180, -45, 1, "\xC2\xB0" }, { "blur", 0, 500, 16, 3, " px" }, { "grow", 0, 200, 0, 2, " px" }, { "opacity", 0, 100, 50, 1, " %" } }, { 0xFF000000 } },
    { "glow", 7, 2, { { "size", 0, 500, 32, 3, " px" }, { "grow", 0, 200, 0, 2, " px" }, { "opacity", 0, 100, 100, 1, " %" }, { "angle", -180, 180, 0, 1, "\xC2\xB0" }, { "fade", 0, 100, 0, 1, " %" }, { "along", 0, 0, 0, 0, "" }, { "inside", 0, 0, 0, 0, "" } },
        { 0xFFFFE6A8, 0xFFFF7A3C } },
    { "outline", 3, 1, { { "width", 0, 200, 4, 2, " px" }, { "opacity", 0, 100, 100, 1, " %" }, { "inside", 0, 0, 0, 0, "" } }, { 0xFFFFFFFF } },
    { "color", 5, 0, { { "warmth", -100, 100, 0, 1, "" }, { "tint", -100, 100, 0, 1, "" }, { "exposure", -5, 5, 0, 1, " EV" }, { "contrast", -100, 100, 0, 1, "" }, { "saturation", -100, 100, 0, 1, "" } }, { 0 } },
    { "levels", 5, 0, { { "black", 0, 254, 0, 1, "" }, { "middle", .1f, 10, 1, 3, "" }, { "white", 1, 255, 255, 1, "" }, { "darkest", 0, 255, 0, 1, "" }, { "lightest", 0, 255, 255, 1, "" } }, { 0 } },
};

Fx fx_usual(FxKind kind)
{
    Fx f = { .kind = kind };
    for (int i = 0; i < fx_info[kind].values; i++) f.v[i] = fx_info[kind].value[i].usual;
    for (int i = 0; i < 2; i++) f.color[i] = fx_info[kind].color[i];
    return f;
}

void fx_tidy(Fx *f)
{
    for (int i = 0; i < FX_VALUES; i++) {
        const FxValue *v = &fx_info[f->kind].value[i];
        if (i >= fx_info[f->kind].values) f->v[i] = 0;
        else if (v->lo == v->hi) f->v[i] = f->v[i] != 0;
        else f->v[i] = f->v[i] >= v->lo ? fmin2(f->v[i], v->hi) : v->lo;
    }
    for (int i = 0; i < 2; i++) f->color[i] = i < fx_info[f->kind].colors ? f->color[i] | 0xFF000000u : 0;
}

Effects *effects_new(const Effects *like)
{
    Effects *e = mem_alloc(sizeof *e);
    if (like) *e = *like;
    e->refs = 1;
    return e;
}

Effects *effects_ref(Effects *e) { if (e) InterlockedIncrement(&e->refs); return e; }
void effects_free(Effects *e) { if (e && !InterlockedDecrement(&e->refs)) mem_free(e); }

bool effects_same(const Effects *a, const Effects *b)
{
    int na = a ? a->n : 0, nb = b ? b->n : 0;
    if (na != nb) return false;
    for (int i = 0; i < na; i++) {
        const Fx *x = &a->v[i], *y = &b->v[i];
        if (x->kind != y->kind || x->off != y->off || memcmp(x->v, y->v, sizeof x->v) || memcmp(x->color, y->color, sizeof x->color)) return false;
    }
    return true;
}

bool effects_work(const Effects *e)
{
    for (int i = 0; e && i < e->n; i++) if (!e->v[i].off) return true;
    return false;
}
