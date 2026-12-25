#include "files/effects_json.h"
#include "doc/blend.h"
#include "doc/document.h"
#include "doc/halo.h"

static float usual(const FxInfo *info, int k) { return info->value[k].usual; }

static void write_halo(JsonOut *w, const Fx *f)
{
    char s[16];
    if (f->v[HALO_BLEND] != BLEND_NORMAL) jw_str(w, "blend", blend_ids[(int)f->v[HALO_BLEND]]);
    if ((Even)f->v[HALO_SYMMETRY] != EVEN_ALL) jw_str(w, "symmetry", even_ids[(int)f->v[HALO_SYMMETRY]]);
    jw_begin(w, "points", '[');
    for (int i = 0; i < f->points; i++) {
        const HaloPoint *p = &f->point[i];
        jw_begin(w, NULL, '{');
        jw_num(w, "x", p->x);
        jw_num(w, "y", p->y);
        snprintf(s, sizeof s, "#%06X%02X", p->color & 0xFFFFFF, p->color >> 24);
        jw_str(w, "color", s);
        jw_end(w, '}');
    }
    jw_end(w, ']');
}

void effects_write(JsonOut *w, const Effects *e)
{
    jw_begin(w, "effects", '[');
    for (int i = 0; i < e->n; i++) {
        const Fx *f = &e->v[i];
        const FxInfo *info = &fx_info[f->kind];
        jw_begin(w, NULL, '{');
        jw_str(w, "kind", info->id);
        if (f->off) jw_bool(w, "off", true);
        for (int k = 0; k < info->values; k++) {
            if (f->kind == FX_HALO && (k == HALO_BLEND || k == HALO_SYMMETRY)) continue;
            if (f->v[k] != usual(info, k)) jw_num(w, info->value[k].id, f->v[k]);
        }
        if (f->kind == FX_HALO) write_halo(w, f);
        jw_end(w, '}');
    }
    jw_end(w, ']');
}

static void read_halo(const Json *j, Fx *f)
{
    f->v[HALO_BLEND] = (float)blend_find(json_str(j, "blend", ""));
    f->v[HALO_SYMMETRY] = EVEN_ALL;
    for (int i = 0; i < EVEN_COUNT; i++) if (!strcmp(even_ids[i], json_str(j, "symmetry", ""))) f->v[HALO_SYMMETRY] = (float)i;
    f->points = 0;
    json_each(p, json_get(j, "points")) {
        HaloPoint q = { (float)json_num(p, "x", 0), (float)json_num(p, "y", 0), 0 };
        if (f->points < HALO_POINTS && parse_hex_color(json_str(p, "color", ""), &q.color)) f->point[f->points++] = q;
    }
}

/* ---- those before 0.8 ---- */

static u32 faded(u32 c, double a) { return (c & 0xFFFFFF) | (u32)(fmin(1, fmax(0, a)) * 255 + .5) << 24; }

static u32 mixed(u32 a, u32 b, double t)
{
    u32 o = 0;
    for (int k = 0; k < 24; k += 8) o |= (u32)((double)(a >> k & 255) + ((double)(b >> k & 255) - (double)(a >> k & 255)) * t + .5) << k;
    return o;
}

/* How much of a blurred edge there is at so many sigmas of it. */
static double left(double sigmas) { return .5 * erfc(sigmas / 1.4142135623730951); }

/* A shadow, a glow and an outline were three; what they did is a halo that is nearly the same. */
static bool read_old(const Json *j, Fx *f)
{
    const char *kind = json_str(j, "kind", "");
    bool shadow = !strcmp(kind, "shadow"), glow = !strcmp(kind, "glow"), outline = !strcmp(kind, "outline");
    if (!shadow && !glow && !outline) return false;
    memset(f, 0, sizeof *f);
    f->kind = FX_HALO;
    f->v[HALO_LIGHT] = usual(&fx_info[FX_HALO], HALO_LIGHT);
    u32 c = shadow ? 0 : glow ? 0xFFE6A8 : 0xFFFFFF, c2 = 0xFF7A3C;
    parse_hex_color(json_str(j, "color", ""), &c);
    parse_hex_color(json_str(j, "color2", ""), &c2);
    double opacity = json_num(j, "opacity", shadow ? 50 : 100) / 100, grow = fmax(0, json_num(j, "grow", 0));
    double sigma = fmax(0, json_num(j, glow ? "size" : "blur", glow ? 32 : 16)) / 2, length = outline ? json_num(j, "width", 4) : grow + sigma * 2.2;
    f->v[HALO_INSIDE] = !shadow && json_num(j, "inside", 0) != 0;
    if (shadow) {
        double a = json_num(j, "angle", -45) * IRO_PI / 180, d = json_num(j, "distance", 12);
        f->v[HALO_X] = (float)(cos(a) * d);
        f->v[HALO_Y] = (float)(sin(a) * d);
    }
    for (int k = HALO_RIGHT; k <= HALO_DOWN; k++) f->v[k] = (float)length;
    if (outline || sigma <= 0 || length <= 0) { f->point[f->points++] = (HaloPoint){ 0, 0, faded(c, opacity) }; return true; }
    double flat = grow / length;
    if (shadow) {
        static const double at[] = { 0, .3, .6, 1 };
        if (flat > .01) f->point[f->points++] = (HaloPoint){ 0, 0, faded(c, opacity) };
        for (int i = 0; i < COUNT(at); i++) f->point[f->points++] = (HaloPoint){ (float)(flat + (1 - flat) * at[i]), 0, faded(c, opacity * (i == 3 ? 0 : fmin(1, 2 * left(at[i] * 2.2)))) };
        return true;
    }
    double fade = fmin(1, fmax(0, json_num(j, "fade", 0) / 100)), turn = json_num(j, "angle", 0) * IRO_PI / 180;
    bool along = json_num(j, "along", 0) != 0, ring = fade <= 0 && !along;
    static const double at[] = { 0, .4, 1 };
    f->v[HALO_SYMMETRY] = ring ? EVEN_ALL : EVEN_NONE;
    if (ring && flat > .01) f->point[f->points++] = (HaloPoint){ 0, 0, faded(c, opacity) };
    for (int i = 0; i < COUNT(at); i++) {
        double r = flat + (1 - flat) * at[i], near_ = i == 2 ? 0 : fmin(1, 2 * left(at[i] * 2.2));
        if (ring) { f->point[f->points++] = (HaloPoint){ (float)r, 0, faded(mixed(c, c2, 1 - near_), opacity * near_) }; continue; }
        /* already at the edge each side was of its own: a small ring around the middle says so */
        for (int k = 0; k < 8; k++) {
            double a = turn + k * IRO_PI / 4, t = .5 + .5 * cos(a - turn), q = fmax(r, .06);
            f->point[f->points++] = (HaloPoint){ (float)(cos(a) * q), (float)(sin(a) * q), faded(mixed(c, c2, along ? t : 1 - near_), opacity * near_ * (1 - fade * (1 - t))) };
        }
    }
    return true;
}

Effects *effects_read(const Json *list)
{
    if (!list || list->type != JSON_ARR) return NULL;
    Effects *e = effects_new(NULL);
    json_each(j, list) {
        int kind = 0;
        Fx f;
        if (e->n == FX_MOST) break;
        if (!read_old(j, &f)) {
            while (kind < FX_KINDS && strcmp(fx_info[kind].id, json_str(j, "kind", ""))) kind++;
            if (kind == FX_KINDS) continue;
            memset(&f, 0, sizeof f);
            f.kind = (FxKind)kind;
            for (int k = 0; k < fx_info[kind].values; k++) f.v[k] = (float)json_num(j, fx_info[kind].value[k].id, usual(&fx_info[kind], k));
            if (kind == FX_HALO) read_halo(j, &f);
        }
        f.off = json_bool(j, "off", false);
        fx_tidy(&f);
        f.id = doc_new_id();
        e->v[e->n++] = f;
    }
    if (e->n) return e;
    effects_free(e);
    return NULL;
}
