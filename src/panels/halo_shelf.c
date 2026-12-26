#include "panels/halo_shelf.h"
#include "app/halos.h"
#include "core/str.h"
#include "doc/blend.h"
#include "doc/halo.h"
#include "fx/halo_map.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "ui/menu.h"
#include "ui/values.h"

#define CELL 42.f

/* ---- how each one looks ---- */

typedef struct { Fx of; u32 tex, rev, epoch, back, body; int w; } Thumb;
static VEC(Thumb) thumbs;
typedef struct { const HaloMap *m; const Fx *f; u32 *out; u32 back, body; int w; float half, scale; } Work;

static void add(float to[3], const float h[4], float k, Blend how)
{
    bool light = how == BLEND_SCREEN || how == BLEND_ADD;
    for (int c = 0; c < 3; c++) to[c] = light ? to[c] + h[c] * k * (1 - to[c]) : to[c] * (1 - h[3] * k) + h[c] * k;
}

static void row(int y, void *ctx)
{
    const Work *w = ctx;
    const float *v = w->f->v;
    bool in_ = v[HALO_INSIDE] != 0;
    float mid = (float)w->w / 2, round_ = w->half * .45f, b[3], q[3];
    for (int c = 0; c < 3; c++) { b[c] = (float)(w->back >> 8 * c & 255) / 255; q[c] = (float)(w->body >> 8 * c & 255) / 255; }
    for (int x = 0; x < w->w; x++) {
        float px = (float)x + .5f - mid, py = (float)y + .5f - mid, at[3], own[3], d[2];
        memcpy(at, b, sizeof at);
        memcpy(own, q, sizeof own);
        for (int k = 0; k < 2; k++) {   /* from the edge of the shape, and from that of its halo */
            float ax = fabsf(px - (k ? v[HALO_X] * w->scale : 0)) - w->half + round_, ay = fabsf(py + (k ? v[HALO_Y] * w->scale : 0)) - w->half + round_;
            d[k] = hypotf(fmax2(ax, 0), fmax2(ay, 0)) + fmin2(fmax2(ax, ay), 0) - round_;
        }
        float hx = px - v[HALO_X] * w->scale, hy = -(py + v[HALO_Y] * w->scale), l = hypotf(hx, hy), far_ = in_ ? -d[1] : d[1], h[4];
        float length = (l > 0 ? halo_reach(v, hx / l, hy / l) : v[HALO_RIGHT]) * w->scale, sure = fmin2(1, l / w->half);
        float cover = fclamp(fmax2(length, 0) - far_ + .5f, 0, 1);
        halo_look(w->m, l > 0 ? hx : 1, hy, length > 0 ? fmax2(0, far_) / length : far_ > 0 ? 1 : 0, sure, h);
        add(in_ ? own : at, h, cover, (Blend)v[HALO_BLEND]);
        float k = fclamp(.5f - d[0], 0, 1);
        u32 o = 0xFF000000u;
        for (int c = 0; c < 3; c++) o |= (u32)(fclamp(at[c] + (own[c] - at[c]) * k, 0, 1) * 255 + .5f) << 8 * c;
        w->out[y * w->w + x] = o;
    }
}

static void thumb(int i, Rect r, const Fx *f, bool hot)
{
    while (thumbs.n <= i) vec_push(&thumbs, (Thumb){ 0 });
    Thumb *t = &thumbs.v[i];
    int w = (int)rect_w(r);
    u32 back = hot ? theme.press : theme.raised, body = color_mix(theme.raised, theme.text, .5f);
    if (w < 8) return;
    if (!t->tex || t->w != w || t->back != back || t->body != body || t->epoch != texture_epoch() || memcmp(&t->of, f, sizeof *f)) {
        static HaloMap map;
        float most = 1;
        for (int k = 0; k < 4; k++) most = fmax2(most, f->v[HALO_RIGHT + k]);
        most += fmax2(fabsf(f->v[HALO_X]), fabsf(f->v[HALO_Y]));
        Work k = { .m = &map, .f = f, .back = back, .body = body, .w = w, .half = (float)w * .2f };
        k.scale = fmin2((float)w * .29f / most, .45f * ui_scale());
        k.out = mem_alloc((size_t)w * (size_t)w * sizeof *k.out);
        halo_map(&map, f);
        jobs_for(w, row, &k);
        if (!t->tex) t->tex = texture_new();
        texture_set(t->tex, w, w, 1, k.out);
        mem_free(k.out);
        *t = (Thumb){ *f, t->tex, t->rev + 1, texture_epoch(), back, body, w };
    }
    draw_image(r, (Rect){ 0, 0, 1, 1 }, t->tex, t->rev, false);
}

/* ---- the shelf ---- */

static struct { u32 layer; int fx, forget; bool naming, gone; } want;
static void forget(void *u) { want.forget = (int)(intptr_t)u; want.gone = true; ui_dirty_all(); }

bool halo_shelf(Rect *c, Fx *f, int i, u32 layer)
{
    if (!section(c, "halo.made")) return false;
    if (want.gone) { want.gone = false; if (want.forget < halos_count()) halos_forget(want.forget); }
    bool changed = false, mine = want.layer == layer && want.fx == i;
    int n = HALO_PRESETS + halos_count(), cols = imax(1, (int)((rect_w(*c) + dp(ROW_GAP)) / dp(CELL + ROW_GAP)));
    float side = floorf((rect_w(*c) + dp(ROW_GAP)) / (float)cols - dp(ROW_GAP));
    for (int k = 0; k <= n; k += cols) {
        Rect line = cut_top(c, side);
        for (int q = k; q <= n && q < k + cols; q++) {
            Rect r = cut_left(&line, side);
            u32 id = ui_id("halo made", i * 4096 + q);
            cut_left(&line, dp(ROW_GAP));
            if (q == n) {               /* and one more place, for this one */
                if (!icon_button(id, r, "plus", tr("halo.keep"), false)) continue;
                char name[64];
                snprintf(name, sizeof name, "%s %d", tr("fx.halo"), halos_count() + 1);
                want.layer = layer;
                want.fx = i;
                want.naming = mine = true;
                text_field_begin(ui_id("halo name", i), name);
                continue;
            }
            char key[32];
            Act a = ui_act(id, r);
            Fx is = q < HALO_PRESETS ? halo_preset(q) : *halos_at(q - HALO_PRESETS);
            if (!rect_empty(rect_and(r, clip_now()))) thumb(q, r, &is, a.hot);
            if (q < HALO_PRESETS) snprintf(key, sizeof key, "halo.%s", halo_preset_ids[q]);
            if (a.hot) ui_tip(id, r, q < HALO_PRESETS ? tr(key) : halos_name(q - HALO_PRESETS));
            if (a.clicked) { halo_dress(f, &is); changed = true; }
            if (a.menu && q >= HALO_PRESETS) {
                MenuItem m = { .run = forget, .user = (void *)(intptr_t)(q - HALO_PRESETS) };
                str_copy(m.label, sizeof m.label, tr("halo.forget"));
                menu_open(&m, 1, r);
            }
        }
        cut_top(c, dp(ROW_GAP));
    }
    if (mine && want.naming) {
        char name[64] = "";
        u32 field = ui_id("halo name", i);
        if (text_field(field, cut_top(c, dp(ROW_H)), name, sizeof name, ALIGN_LEFT) && name[0]) halos_keep(name, f);
        if (!text_field_open(field)) { want.naming = false; ui_dirty_all(); }
        cut_top(c, dp(ROW_GAP));
    }
    return changed;
}
