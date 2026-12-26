#include "files/effects_json.h"
#include "doc/blend.h"
#include "doc/document.h"
#include "doc/halo.h"

static float usual(const FxInfo *info, int k) { return info->value[k].usual; }

static void write_points(JsonOut *w, const Fx *f)
{
    char s[16];
    jw_begin(w, f->kind == FX_FILL ? "stops" : "points", '[');
    for (int i = 0; i < f->points; i++) {
        const HaloPoint *p = &f->point[i];
        jw_begin(w, NULL, '{');
        jw_num(w, f->kind == FX_FILL ? "at" : "x", p->x);
        if (f->kind != FX_FILL) jw_num(w, "y", p->y);
        snprintf(s, sizeof s, "#%06X%02X", p->color & 0xFFFFFF, p->color >> 24);
        jw_str(w, "color", s);
        if (p->mix) jw_bool(w, "auto", true);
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
            int n;
            const char *const *words = fx_words(f->kind, k, &n);
            if (f->v[k] == usual(info, k)) continue;
            if (words) jw_str(w, info->value[k].id, words[iclamp((int)f->v[k], 0, n - 1)]); else jw_num(w, info->value[k].id, f->v[k]);
        }
        if (f->points) write_points(w, f);
        jw_end(w, '}');
    }
    jw_end(w, ']');
}

static void read_points(const Json *j, Fx *f)
{
    bool fill = f->kind == FX_FILL;
    f->points = 0;
    json_each(p, json_get(j, fill ? "stops" : "points")) {
        HaloPoint q = { (float)json_num(p, fill ? "at" : "x", 0), (float)json_num(p, "y", 0), 0, json_bool(p, "auto", false) };
        if (f->points < HALO_POINTS && parse_hex_color(json_str(p, "color", ""), &q.color)) f->point[f->points++] = q;
    }
}

static float read_value(const Json *j, FxKind kind, int k)
{
    int n;
    const FxValue *v = &fx_info[kind].value[k];
    const char *const *words = fx_words(kind, k, &n);
    if (!words) return (float)json_num(j, v->id, v->usual);
    for (int i = 0; i < n; i++) if (!strcmp(words[i], json_str(j, v->id, ""))) return (float)i;
    return v->usual;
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
    if (outline || sigma <= 0 || length <= 0) { f->point[f->points++] = (HaloPoint){ 0, 0, faded(c, opacity), 0 }; return true; }
    double flat = grow / length;
    if (shadow) {
        static const double at[] = { 0, .3, .6, 1 };
        if (flat > .01) f->point[f->points++] = (HaloPoint){ 0, 0, faded(c, opacity), 0 };
        for (int i = 0; i < COUNT(at); i++) f->point[f->points++] = (HaloPoint){ (float)(flat + (1 - flat) * at[i]), 0, faded(c, opacity * (i == 3 ? 0 : fmin(1, 2 * left(at[i] * 2.2)))), 0 };
        return true;
    }
    double fade = fmin(1, fmax(0, json_num(j, "fade", 0) / 100)), turn = json_num(j, "angle", 0) * IRO_PI / 180;
    bool along = json_num(j, "along", 0) != 0, ring = fade <= 0 && !along;
    static const double at[] = { 0, .4, 1 };
    f->v[HALO_SYMMETRY] = ring ? EVEN_ALL : EVEN_NONE;
    if (ring && flat > .01) f->point[f->points++] = (HaloPoint){ 0, 0, faded(c, opacity), 0 };
    for (int i = 0; i < COUNT(at); i++) {
        double r = flat + (1 - flat) * at[i], near_ = i == 2 ? 0 : fmin(1, 2 * left(at[i] * 2.2));
        if (ring) { f->point[f->points++] = (HaloPoint){ (float)r, 0, faded(mixed(c, c2, 1 - near_), opacity * near_), 0 }; continue; }
        /* already at the edge each side was of its own: a small ring around the middle says so */
        for (int k = 0; k < 8; k++) {
            double a = turn + k * IRO_PI / 4, t = .5 + .5 * cos(a - turn), q = fmax(r, .06);
            f->point[f->points++] = (HaloPoint){ (float)(cos(a) * q), (float)(sin(a) * q), faded(mixed(c, c2, along ? t : 1 - near_), opacity * near_ * (1 - fade * (1 - t))), 0 };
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
            for (int k = 0; k < fx_info[kind].values; k++) f.v[k] = read_value(j, (FxKind)kind, k);
            if (kind == FX_HALO || kind == FX_FILL) read_points(j, &f);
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
