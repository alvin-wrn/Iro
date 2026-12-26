#include "doc/blend.h"
#include "doc/effects.h"
#include "doc/fill.h"
#include "doc/halo.h"
#include "platform/win.h"

const char *const even_ids[EVEN_COUNT] = { "all", "both", "sides", "updown", "none" };

const FxInfo fx_info[FX_KINDS] = {
    { "blur", 1, { { "radius", 0, 500, 8, 3, " px" } } },
    { "halo", 13, { { "right", 0, 1000, 24, 3, " px" }, { "up", 0, 1000, 24, 3, " px" }, { "left", 0, 1000, 24, 3, " px" }, { "down", 0, 1000, 24, 3, " px" },
        { "x", -1000, 1000, 0, 1, " px" }, { "y", -1000, 1000, 0, 1, " px" }, { "blend", 0, BLEND_COUNT - 1, BLEND_NORMAL, 1, "" }, { "symmetry", 0, EVEN_COUNT - 1, EVEN_ALL, 1, "" },
        { "inside", 0, 0, 0, 0, "" }, { "islands", 0, 0, 0, 0, "" }, { "tips", 0, 100, 0, 1, " %" }, { "hollows", 0, 100, 0, 1, " %" }, { "light", 100, 400, 100, 1, " %" } } },
    { "color", 5, { { "warmth", -100, 100, 0, 1, "" }, { "tint", -100, 100, 0, 1, "" }, { "exposure", -5, 5, 0, 1, " EV" }, { "contrast", -100, 100, 0, 1, "" }, { "saturation", -100, 100, 0, 1, "" } } },
    { "levels", 5, { { "black", 0, 254, 0, 1, "" }, { "middle", .1f, 10, 1, 3, "" }, { "white", 1, 255, 255, 1, "" }, { "darkest", 0, 255, 0, 1, "" }, { "lightest", 0, 255, 255, 1, "" } } },
    { "fill", 8, { { "shape", 0, FILL_SHAPES - 1, FILL_SOLID, 1, "" }, { "relative", 0, FILL_FRAMES - 1, FILL_CONTENT, 1, "" }, { "blend", 0, BLEND_COUNT - 1, BLEND_NORMAL, 1, "" }, { "opacity", 0, 100, 100, 1, " %" },
        { "angle", -360, 360, 90, 1, "\xC2\xB0" }, { "scale", 1, 1000, 100, 3, " %" }, { "x", -200, 200, 0, 1, " %" }, { "y", -200, 200, 0, 1, " %" } } },
};

const char *const *fx_words(FxKind kind, int value, int *n)
{
    *n = BLEND_COUNT;
    if (kind == FX_HALO ? value == HALO_BLEND : kind == FX_FILL && value == FILL_BLEND) return blend_ids;
    *n = EVEN_COUNT;
    if (kind == FX_HALO && value == HALO_SYMMETRY) return even_ids;
    *n = FILL_SHAPES;
    if (kind == FX_FILL && value == FILL_SHAPE) return fill_shape_ids;
    *n = FILL_FRAMES;
    return kind == FX_FILL && value == FILL_FRAME ? fill_frame_ids : NULL;
}

Fx fx_usual(FxKind kind)
{
    if (kind == FX_HALO) return halo_preset(0);
    Fx f;
    memset(&f, 0, sizeof f);
    f.kind = kind;
    for (int i = 0; i < fx_info[kind].values; i++) f.v[i] = fx_info[kind].value[i].usual;
    if (kind == FX_FILL) { f.points = 2; f.point[0].color = 0xFF000000u; f.point[1] = (HaloPoint){ 1, 0, 0xFFFFFFFFu, 0 }; }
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
    f->points = f->kind == FX_HALO || f->kind == FX_FILL ? iclamp(f->points, 0, HALO_POINTS) : 0;
    if (f->kind == FX_FILL) { fill_tidy(f); return; }
    if (f->kind == FX_HALO) { f->v[HALO_BLEND] = floorf(f->v[HALO_BLEND]); f->v[HALO_SYMMETRY] = floorf(f->v[HALO_SYMMETRY]); }
    for (int i = 0; i < f->points; i++) { f->point[i].mix = f->point[i].mix != 0; halo_keep(f, &f->point[i]); }
    if (f->kind == FX_HALO) halo_mix(f);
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

static bool same(const Fx *x, const Fx *y)
{
    return x->kind == y->kind && x->off == y->off && !memcmp(x->v, y->v, sizeof x->v) && x->points == y->points && !memcmp(x->point, y->point, (size_t)x->points * sizeof *x->point);
}

bool effects_same(const Effects *a, const Effects *b)
{
    int na = a ? a->n : 0, nb = b ? b->n : 0;
    if (na != nb) return false;
    for (int i = 0; i < na; i++) if (!same(&a->v[i], &b->v[i])) return false;
    return true;
}

bool effects_work(const Effects *e)
{
    for (int i = 0; e && i < e->n; i++) if (!e->v[i].off) return true;
    return false;
}
