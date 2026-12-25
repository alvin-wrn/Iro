#include "panels/halo_editor.h"
#include "panels/fx_props.h"
#include "app/halos.h"
#include "core/str.h"
#include "doc/blend.h"
#include "dock/dock.h"
#include "doc/document.h"
#include "doc/halo.h"
#include "fx/halo_map.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "tools/color.h"
#include "ui/menu.h"
#include "ui/widgets.h"

#define FINE 2                          /* the picture is made this much larger, and seen smooth */
#define FLAT .5f                        /* the relief is seen from this high, and rises this much */
#define RISE .62f
#define LOW .3f

static bool relief;

/* ---- the picture of the plane ---- */

typedef struct { u32 tex, rev, epoch; int w; bool relief; u32 surface; Fx of; } Seen;
typedef struct { const HaloMap *m; u32 *out; int w; float r; bool inside; } Work;

static u32 over(u32 base, const float h[4])
{
    u32 o = 0xFF000000;
    for (int k = 0; k < 3; k++) o |= (u32)(fclamp((float)(base >> 8 * k & 255) / 255 * (1 - h[3]) + h[k], 0, 1) * 255 + .5f) << 8 * k;
    return o;
}

/* From above. What the halo will be on is a little lighter: from the middle outwards, or
   from the ends to the middle, which is then what is left alone. */
static void row_flat(int y, void *ctx)
{
    const Work *w = ctx;
    float c = (float)w->w / 2, cell = dp(5) * FINE;
    for (int x = 0; x < w->w; x++) {
        float px = ((float)x + .5f - c) / w->r, py = (c - (float)y - .5f) / w->r, d = hypotf(px, py), h[4] = { 0 };
        u32 out = w->inside ? color_mix(theme.surface, theme.accent, .16f) : theme.surface;
        float in_ = fclamp((1 - d) * w->r / FINE + .5f, 0, 1);
        if (in_ > 0) {
            u32 base = ((int)((float)x / cell) + (int)((float)y / cell)) & 1 ? theme.checker_a : theme.checker_b;
            base = color_mix(base, theme.accent, w->inside ? .22f * fmin2(1, d) : .22f * fmax2(0, 1 - .8f * d));
            halo_look(w->m, px, py, d, 1, h);
            out = color_mix(out, over(base, h), in_);
        }
        w->out[(size_t)y * (size_t)w->w + (size_t)x] = out;
    }
}

/* As a hill, as high as it is opaque: each column from the front to the back, and only
   what rises over what was already there is seen. */
static void column_relief(int x, void *ctx)
{
    const Work *w = ctx;
    float c = (float)w->w / 2, X = ((float)x + .5f - c) / w->r, base = c + LOW * w->r;
    for (int y = 0; y < w->w; y++) w->out[(size_t)y * (size_t)w->w + (size_t)x] = theme.surface;
    if (fabsf(X) >= 1) return;
    float end = sqrtf(1 - X * X), top = base + end * FLAT * w->r;
    int steps = imax(2, (int)(2 * end * w->r));
    u32 dark = color_mix(theme.press, theme.muted, .25f);
    for (int i = 0; i <= steps; i++) {
        float Y = -end + 2 * end * (float)i / (float)steps, d = hypotf(X, Y), h[4], side[4], back[4];
        halo_look(w->m, X, Y, d, 1, h);
        float s = base - Y * FLAT * w->r - h[3] * RISE * w->r;
        if (s >= top) continue;
        halo_look(w->m, X + .02f, Y, hypotf(X + .02f, Y), 1, side);
        halo_look(w->m, X, Y + .02f, hypotf(X, Y + .02f), 1, back);
        float light = fclamp(.86f + (side[3] - h[3]) * 5 + (back[3] - h[3]) * 2.5f, .45f, 1.15f), k = .25f + .75f * h[3];
        /* rings and axes, to follow the shape */
        float mark = fminf(fabsf(d * 4 - roundf(d * 4)) / 4, fmin2(fabsf(X), fabsf(Y))) * w->r / FINE;
        if (mark < .6f) light *= .82f;
        float rgb[4] = { 0, 0, 0, 1 };
        for (int e = 0; e < 3; e++) rgb[e] = ((float)(dark >> 8 * e & 255) / 255 * (1 - k) + (h[3] > 0 ? h[e] / h[3] : 0) * k) * light;
        u32 color = i ? over(0, rgb) : color_mix(dark, theme.surface, .4f);
        for (int y = imax(0, (int)ceilf(s)); y < imin(w->w, (int)ceilf(top)); y++) w->out[(size_t)y * (size_t)w->w + (size_t)x] = color;
        top = s;
    }
}

static void picture(Rect r, const Fx *f, int i, float radius)
{
    static Seen all[FX_MOST];
    Seen *s = &all[i];
    int w = (int)rect_w(r) * FINE;
    if (!s->tex || s->w != w || s->relief != relief || s->epoch != texture_epoch() || s->surface != theme.surface || memcmp(&s->of, f, sizeof *f)) {
        Work k = { .w = w, .r = radius * FINE, .inside = f->v[HALO_INSIDE] != 0 };
        HaloMap *m = mem_alloc(sizeof *m);
        halo_map(m, f);
        k.m = m;
        k.out = mem_alloc((size_t)w * (size_t)w * sizeof *k.out);
        jobs_for(w, relief ? column_relief : row_flat, &k);
        if (!s->tex) s->tex = texture_new();
        texture_set(s->tex, w, w, 1, k.out);
        s->rev++;
        s->w = w;
        s->relief = relief;
        s->epoch = texture_epoch();
        s->surface = theme.surface;
        s->of = *f;
        mem_free(k.out);
        mem_free(m);
    }
    draw_image(r, (Rect){ 0, 0, 1, 1 }, s->tex, s->rev, false);
}

/* ---- what is held ---- */

enum { NOTHING, KNOB, MIDDLE, SIDE };
static struct { u32 layer; int fx, point; float turn[HALO_POINTS]; } chosen = { .point = -1 };     /* turn: where on its ring each one was put */
static struct { int what, side; bool moving; float x, y, from[2], off[2], scale; } held;
static bool ours;                       /* the halo being drawn is the one with something chosen */
static bool recolor;

/* What is chosen has the colour in use: the one it had is taken, and from then on it follows it. */
static void follow_color(void)
{
    const Canvas *c = project_canvas();
    if (c && chosen.point >= 0 && canvas_layer(c)->id == chosen.layer && fx_picked(c) == chosen.fx && dock_is_visible("tool-options")) recolor = true;
}

static void pick_point(const Fx *f, int i)
{
    chosen.point = i;
    if (i >= 0) color_set_rgb(f->point[i].color | 0xFF000000);
    recolor = false;
    color_on_change(follow_color);
}

static void forget_all(void) { chosen.point = -1; memset(chosen.turn, 0, sizeof chosen.turn); }

static void take_out(Fx *f, int i)
{
    if (ours) {
        memmove(chosen.turn + i, chosen.turn + i + 1, (size_t)(HALO_POINTS - i - 1) * sizeof *chosen.turn);
        chosen.turn[HALO_POINTS - 1] = 0;
        chosen.point = -1;
    }
    halo_remove(f, i);
}

static void knob(float x, float y, float r, u32 c, bool on, float a)
{
    draw_rect((Rect){ x - r - 1, y - r - 1, x + r + 1, y + r + 1 }, r + 1, color_alpha(0xFF000000, .45f * a));
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, color_alpha(on ? theme.accent : 0xFFFFFFFF, a));
    r -= dp(2);
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, color_alpha(c | 0xFF000000, a));
}

typedef struct { float cx, cy, r; } Plane;

static void put(const Plane *p, const HaloPoint *h, float x, float y, float *sx, float *sy)
{
    *sx = p->cx + x * p->r;
    *sy = relief ? p->cy + LOW * p->r - y * FLAT * p->r - (float)(h->color >> 24) / 255 * RISE * p->r : p->cy - y * p->r;
}

/* Where a point is seen; the first is the one that is moved. */
static int places(const Fx *f, int i, float at[4][2])
{
    int n = halo_copies(f, i, at);
    if ((Even)f->v[HALO_SYMMETRY] == EVEN_ALL && ours) {
        float r = at[0][0];
        at[0][0] = cosf(chosen.turn[i]) * r;
        at[0][1] = sinf(chosen.turn[i]) * r;
    }
    return n;
}

/* off: from the mouse to where it is seen, to move it without a jump. */
static int under(const Plane *p, const Fx *f, float off[2])
{
    float best = dp(9), at[4][2], x, y;
    int hit = -1;
    off[0] = off[1] = 0;
    for (int i = 0; i < f->points; i++) for (int k = 0, n = places(f, i, at); k < n; k++) {
        put(p, &f->point[i], at[k][0], at[k][1], &x, &y);
        float d = hypotf(in.x - x, in.y - y);
        if (d < best) { best = d; hit = i; off[0] = x - in.x; off[1] = y - in.y; }
    }
    /* a ring is taken from anywhere on it */
    if (hit < 0 && !relief && (Even)f->v[HALO_SYMMETRY] == EVEN_ALL) {
        best = dp(5);
        for (int i = 0; i < f->points; i++) {
            float d = fabsf(hypotf(in.x - p->cx, in.y - p->cy) - f->point[i].x * p->r);
            if (d < best && f->point[i].x > 0) { best = d; hit = i; }
        }
    }
    return hit;
}

static float most(const Fx *f) { float m = 32; for (int k = HALO_RIGHT; k <= HALO_DOWN; k++) m = fmax2(m, f->v[k]); return m; }

/* Pixels of the canvas for each one of the plane, when the middle is moved. */
static float scale_of(const Plane *p, const Fx *f)
{
    return fmax2(most(f), hypotf(f->v[HALO_X], f->v[HALO_Y])) / p->r;
}

static void middle_at(const Plane *p, const Fx *f, float scale, float *x, float *y)
{
    float dx = f->v[HALO_X] / scale, dy = f->v[HALO_Y] / scale, d = hypotf(dx, dy), k = d > p->r ? p->r / d : 1;
    *x = p->cx + dx * k;
    *y = p->cy - dy * k;
}

static const float side_way[4][2] = { { 1, 0 }, { 0, -1 }, { -1, 0 }, { 0, 1 } };       /* on the screen, as HALO_RIGHT and those after it */

static Rect grip(const Plane *p, int k)
{
    float x = p->cx + side_way[k][0] * (p->r + dp(11)), y = p->cy + side_way[k][1] * (p->r + dp(11)), a = side_way[k][0] != 0 ? dp(1.5f) : dp(13), b = side_way[k][0] != 0 ? dp(13) : dp(1.5f);
    return (Rect){ x - a, y - b, x + a, y + b };
}

static void take(const Plane *p, Fx *f, int i, u32 layer, bool *changed)
{
    float mx, my, s = scale_of(p, f);
    held.what = NOTHING;
    held.x = in.x;
    held.y = in.y;
    held.moving = false;
    if (!ours) forget_all();
    ours = true;
    chosen.layer = layer;
    chosen.fx = i;
    int hit = under(p, f, held.off);
    if (hit < 0 && !relief) {
        for (int k = 0; k < 4; k++) if (rect_has(rect_inset(grip(p, k), -dp(5)), in.x, in.y)) {
            held.what = SIDE;
            held.side = k;
            held.from[0] = f->v[HALO_RIGHT + k];
            return;
        }
        middle_at(p, f, s, &mx, &my);
        if (hypotf(in.x - mx, in.y - my) <= dp(14)) {
            held.what = MIDDLE;
            held.scale = s;
            held.from[0] = f->v[HALO_X];
            held.from[1] = f->v[HALO_Y];
            return;
        }
        float x = (in.x - p->cx) / p->r, y = (p->cy - in.y) / p->r;
        if (hypotf(x, y) > 1) { chosen.point = -1; return; }
        hit = halo_add(f, (HaloPoint){ x, y, color_rgb() | 0xFF000000 });
        if (hit < 0) return;
        chosen.turn[hit] = atan2f(y, x);
        *changed = true;
    }
    pick_point(f, hit);
    if (hit < 0) return;
    held.what = KNOB;
    held.from[0] = (float)(f->point[hit].color >> 24);
}

static bool move(const Plane *p, Fx *f)
{
    Fx was = *f;
    float dx = in.x - held.x, dy = in.y - held.y, slow = in.shift ? .1f : 1;
    held.moving |= hypotf(dx, dy) >= dp(3);          /* a click is not a drag */
    if (held.what == KNOB && chosen.point >= 0 && chosen.point < f->points && held.moving) {
        HaloPoint *h = &f->point[chosen.point];
        if (relief) h->color = (h->color & 0xFFFFFF) | (u32)fclamp(held.from[0] - dy / (RISE * p->r) * 255 * slow, 0, 255) << 24;
        else {
            HaloPoint q = { (in.x + held.off[0] - p->cx) / p->r, (p->cy - in.y - held.off[1]) / p->r, h->color };
            /* the middle and the ends are easy to find */
            float d = hypotf(q.x, q.y);
            if (d * p->r < dp(5)) q.x = q.y = 0;
            else if (fabsf(d - 1) * p->r < dp(4)) { q.x /= d; q.y /= d; }
            if (d > 0) chosen.turn[chosen.point] = atan2f(q.y, q.x);
            halo_keep(f, &q);
            bool taken = false;
            for (int i = 0; i < f->points; i++) taken |= i != chosen.point && f->point[i].x == q.x && f->point[i].y == q.y;
            if (!taken) *h = q;
        }
    } else if (held.what == MIDDLE) {
        float x = held.from[0] + dx * held.scale * slow, y = held.from[1] - dy * held.scale * slow;
        if (hypotf(x, y) < dp(5) * held.scale) x = y = 0;
        else if (fabsf(x) < dp(4) * held.scale) x = 0;
        else if (fabsf(y) < dp(4) * held.scale) y = 0;
        f->v[HALO_X] = roundf(fclamp(x, -1000, 1000));
        f->v[HALO_Y] = roundf(fclamp(y, -1000, 1000));
    } else if (held.what == SIDE) {
        float along = dx * side_way[held.side][0] + dy * side_way[held.side][1];
        halo_length(f, HALO_RIGHT + held.side, roundf(fclamp(held.from[0] + along * fmax2(.5f, held.from[0] / p->r) * slow, 0, 1000)));
    }
    return memcmp(&was, f, sizeof was) != 0;
}

static bool plane(Rect r, Fx *f, int i, u32 layer, bool *dragged)
{
    Plane p = { floorf((r.x0 + r.x1) / 2), floorf((r.y0 + r.y1) / 2), rect_w(r) / 2 - dp(15) };
    u32 id = ui_id("plane", i);
    bool changed = false;
    float off[2];
    Act a = ui_act(id, r);
    if (a.pressed) take(&p, f, i, layer, &changed);
    if (a.held) { changed |= move(&p, f); *dragged = true; }
    if (a.menu) {
        int hit = under(&p, f, off);
        if (hit >= 0) { take_out(f, hit); changed = true; }
    }
    if (rect_empty(rect_and(r, clip_now()))) return changed;
    picture(r, f, i, p.r);
    int on = ours ? chosen.point : -1, hot = a.hot && !a.held ? under(&p, f, off) : -1;
    float at[4][2], x, y, mx = p.cx, my = p.cy;
    char said[48] = "";
    if (!relief) {
        u32 faint = color_alpha(theme.text, .16f);
        draw_rect((Rect){ p.cx - p.r, p.cy, p.cx + p.r, p.cy + 1 }, 0, faint);
        draw_rect((Rect){ p.cx, p.cy - p.r, p.cx + 1, p.cy + p.r }, 0, faint);
        for (int k = 0; k < 4; k++) {
            Rect g = grip(&p, k);
            bool over_ = (a.hot && !a.held && hot < 0 && rect_has(rect_inset(g, -dp(5)), in.x, in.y)) || (a.held && held.what == SIDE && held.side == k);
            draw_rect(g, dp(1.5f), over_ ? theme.accent : theme.muted);
            if (!over_) continue;
            char key[32];
            snprintf(key, sizeof key, "fx.halo.%s", fx_info[FX_HALO].value[HALO_RIGHT + k].id);
            snprintf(said, sizeof said, "%s: %g px", tr(key), (double)f->v[HALO_RIGHT + k]);
            ui_set_cursor(k & 1 ? CURSOR_NS : CURSOR_WE);
            if (!a.held) ui_tip(id + 1 + (u32)k, g, said);
        }
        /* where the middle falls */
        middle_at(&p, f, a.held && held.what == MIDDLE ? held.scale : scale_of(&p, f), &mx, &my);
        bool near_ = (a.hot && !a.held && hot < 0 && hypotf(in.x - mx, in.y - my) <= dp(14)) || (a.held && held.what == MIDDLE);
        u32 ink = near_ ? theme.accent : 0xFFFFFFFF;
        if (hypotf(mx - p.cx, my - p.cy) > dp(3)) { draw_line(p.cx, p.cy, mx, my, dp(3), 0x80000000); draw_line(p.cx, p.cy, mx, my, dp(1.5f), ink); }
        draw_arc(mx, my, dp(12), dp(4), 0, 2 * IRO_PI, 0x80000000);
        draw_arc(mx, my, dp(11), dp(2), 0, 2 * IRO_PI, ink);
        if (near_) { ui_set_cursor(CURSOR_MOVE); if (!a.held) ui_tip(id + 9, (Rect){ mx - dp(12), my - dp(12), mx + dp(12), my + dp(12) }, tr("halo.middle")); }
        if ((Even)f->v[HALO_SYMMETRY] == EVEN_ALL)
            for (int k = 0; k < f->points; k++) if ((k == on || k == hot) && f->point[k].x > 0) draw_arc(p.cx, p.cy, f->point[k].x * p.r + dp(1), dp(2), 0, 2 * IRO_PI, color_alpha(theme.accent, .8f));
    }
    for (int pass = 0; pass < 2; pass++) for (int k = 0; k < f->points; k++) {
        if ((k == on) != pass) continue;        /* the chosen one over the others */
        for (int n = places(f, k, at), j = n - 1; j >= 0; j--) {
            put(&p, &f->point[k], at[j][0], at[j][1], &x, &y);
            if (relief) {
                float foot = p.cy + LOW * p.r - at[j][1] * FLAT * p.r;
                draw_line(x, y, x, foot, dp(1), color_alpha(k == on ? theme.accent : 0xFFFFFFFF, .6f));
            }
            knob(x, y, dp(k == hot || k == on ? 7 : 6), f->point[k].color, k == on, j ? .55f : 1);
        }
    }
    if (a.held && said[0]) {                    /* while it is dragged there are no tips */
        float half = text_dp(FONT_REGULAR, TEXT_SMALL, said) / 2 + dp(8);
        Rect box = { floorf(p.cx - half), p.cy + dp(24), ceilf(p.cx + half), p.cy + dp(44) };
        draw_rect(box, dp(3), theme.popup);
        draw_text(box, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.text, said);
    }
    if (hot >= 0) ui_set_cursor(relief ? CURSOR_NS : CURSOR_HAND);
    else if (a.hot && !relief && ui_active() != id && hypotf(in.x - p.cx, in.y - p.cy) < p.r && hypotf(in.x - mx, in.y - my) > dp(14)) ui_set_cursor(CURSOR_CROSS);
    return changed;
}

/* ---- those already made ---- */

static struct { u32 layer; int fx, what; bool ready, naming; } want;
enum { SAVE = 1000, FORGET = 2000 };
static void pick(void *u) { want.what = (int)(intptr_t)u; want.ready = true; }

static MenuItem item(const char *label, int group, int what)
{
    MenuItem m = { .group = group, .run = pick, .user = (void *)(intptr_t)what };
    str_copy(m.label, sizeof m.label, label);
    return m;
}

static int forgetting(const char *name, MenuItem *out, int cap)
{
    int n = 0;
    (void)name;
    for (; n < halos_count() && n < cap; n++) out[n] = item(halos_name(n), 0, FORGET + n);
    return n;
}

static bool made(Rect r, Fx *f, int i, u32 layer)
{
    bool mine = want.layer == layer && want.fx == i, changed = false;
    u32 field = ui_id("name", i);
    static bool typing;
    if (mine && want.ready) {
        want.ready = false;
        ui_dirty_all();
        if (want.what == SAVE) {
            char name[64];
            snprintf(name, sizeof name, "%s %d", tr("fx.halo"), halos_count() + 1);
            want.naming = typing = true;
            text_field_begin(field, name);
        }
        else if (want.what >= FORGET) halos_forget(want.what - FORGET);
        else {
            Fx like = want.what < HALO_PRESETS ? halo_preset(want.what) : want.what - HALO_PRESETS < halos_count() ? *halos_at(want.what - HALO_PRESETS) : *f;
            halo_dress(f, &like);
            if (chosen.layer == layer && chosen.fx == i) forget_all();
            changed = true;
        }
    }
    if (mine && want.naming) {
        char name[64] = "";
        if (text_field(field, r, name, sizeof name, ALIGN_LEFT) && name[0]) halos_keep(name, f);
        if (!text_field_open(field)) { want.naming = false; ui_dirty_all(); }
        return changed;
    }
    if (!button(ui_id("made", i), r, tr("halo.made"), BUTTON_PLAIN, true)) return changed;
    MenuItem m[64];
    int n = 0;
    for (int k = 0; k < HALO_PRESETS; k++) { char key[32]; snprintf(key, sizeof key, "halo.%s", halo_preset_ids[k]); m[n++] = item(tr(key), 0, k); }
    for (int k = 0; k < halos_count() && n < COUNT(m) - 2; k++) m[n++] = item(halos_name(k), 1, HALO_PRESETS + k);
    m[n++] = item(tr("halo.keep"), 2, SAVE);
    if (halos_count()) { m[n] = item(tr("halo.forget"), 2, 0); str_copy(m[n++].sub, sizeof m[0].sub, "halos"); }
    want.layer = layer;
    want.fx = i;
    want.ready = false;
    menu_set_filler(forgetting);
    menu_open(m, n, r);
    return changed;
}

/* ---- all of it ---- */

static bool length(Rect *c, Fx *f, int i, int side, const char *key, bool *dragged)
{
    double d = f->v[side];
    const FxValue *v = &fx_info[FX_HALO].value[side];
    bool hit = slider(ui_id("length", i * 8 + side), cut_top(c, dp(ROW_H)), tr(key), &d, v->lo, v->hi, v->curve, v->unit);
    cut_top(c, dp(ROW_GAP));
    if (hit) { halo_length(f, side, (float)d); *dragged = true; }
    return hit;
}

bool halo_editor(Rect *c, Fx *f, int i, u32 layer, bool *dragged)
{
    bool changed = false;
    char key[48];
    ours = chosen.layer == layer && chosen.fx == i;
    Rect top = cut_top(c, dp(ROW_H)), eye = cut_right(&top, dp(ROW_H));
    cut_right(&top, dp(ROW_GAP));
    changed |= made(top, f, i, layer);
    if (icon_button(ui_id("relief", i), eye, "relief", tr("halo.relief"), relief)) { relief = !relief; ui_dirty_all(); }
    cut_top(c, dp(ROW_GAP));

    float w = fmin2(rect_w(*c), dp(300));
    Rect pad = cut_top(c, w);
    float x = floorf((pad.x0 + pad.x1 - w) / 2);
    changed |= plane(rect(x, pad.y0, w, w), f, i, layer, dragged);
    cut_top(c, dp(ROW_GAP));

    int on = ours && chosen.point < f->points ? chosen.point : -1;
    if (on >= 0) {
        HaloPoint *p = &f->point[on];
        if (recolor) {
            u32 to = (p->color & 0xFF000000) | (color_rgb() & 0xFFFFFF);
            recolor = false;
            if (to != p->color) { p->color = to; changed = *dragged = true; }
        }
        Rect row = cut_top(c, dp(ROW_H)), sw = cut_left(&row, dp(ROW_H));
        Act a = ui_act(ui_id("ink", i), sw);
        draw_rect(sw, dp(3), a.hot ? theme.text : theme.raised);
        draw_rect(rect_inset(sw, dp(2)), dp(2), p->color | 0xFF000000);
        if (a.hot) ui_tip(ui_id("ink", i), sw, tr("halo.color.hint"));
        if (a.clicked) { color_set_rgb(p->color | 0xFF000000); dock_open("color"); }
        cut_left(&row, dp(ROW_GAP));
        if (small_button(ui_id("remove", i), cut_right(&row, dp(ROW_H)), "clear", tr("halo.remove"), true)) { take_out(f, on); changed = true; }
        else {
            double o = (double)(p->color >> 24) / 2.55;
            cut_right(&row, dp(ROW_GAP));
            if (slider(ui_id("strength", i), row, tr("halo.opacity"), &o, 0, 100, 1, " %")) { p->color = (p->color & 0xFFFFFF) | (u32)(o * 2.55 + .5) << 24; changed = *dragged = true; }
        }
        cut_top(c, dp(ROW_GAP));
    } else cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.muted, tr(relief ? "halo.hint.relief" : "halo.hint"), true) + dp(ROW_GAP));

    Even even = (Even)f->v[HALO_SYMMETRY];
    const char *names[EVEN_COUNT];
    for (int k = 0; k < EVEN_COUNT; k++) { snprintf(key, sizeof key, "halo.even.%s", even_ids[k]); names[k] = tr(key); }
    int now = (int)even;
    if (dropdown(ui_id("even", i), labelled(c, tr("fx.halo.symmetry"), 76), names, EVEN_COUNT, NULL, &now)) { halo_set_even(f, (Even)now); if (ours) forget_all(); changed = true; }

    if (even == EVEN_ALL) changed |= length(c, f, i, HALO_RIGHT, "halo.length", dragged);
    else {
        bool sides = even == EVEN_BOTH || even == EVEN_SIDES, updown = even == EVEN_BOTH || even == EVEN_UPDOWN;
        changed |= length(c, f, i, HALO_RIGHT, sides ? "halo.length.sides" : "fx.halo.right", dragged);
        if (!sides) changed |= length(c, f, i, HALO_LEFT, "fx.halo.left", dragged);
        changed |= length(c, f, i, HALO_UP, updown ? "halo.length.updown" : "fx.halo.up", dragged);
        if (!updown) changed |= length(c, f, i, HALO_DOWN, "fx.halo.down", dragged);
    }
    for (int k = HALO_X; k <= HALO_Y; k++) {
        double d = f->v[k];
        const FxValue *v = &fx_info[FX_HALO].value[k];
        snprintf(key, sizeof key, "fx.halo.%s", v->id);
        if (slider(ui_id("moved", i * 2 + k), cut_top(c, dp(ROW_H)), tr(key), &d, v->lo, v->hi, v->curve, v->unit)) { f->v[k] = (float)d; changed = *dragged = true; }
        cut_top(c, dp(ROW_GAP));
    }

    const char *modes[BLEND_COUNT];
    u8 groups[BLEND_COUNT];
    int blend = (int)f->v[HALO_BLEND];
    for (int k = 0; k < BLEND_COUNT; k++) { snprintf(key, sizeof key, "blend.%s", blend_ids[k]); modes[k] = tr(key); groups[k] = (u8)blend_group((Blend)k); }
    if (dropdown(ui_id("blend", i), labelled(c, tr("fx.halo.blend"), 76), modes, BLEND_COUNT, groups, &blend)) { f->v[HALO_BLEND] = (float)blend; changed = true; }
    for (int k = HALO_INSIDE; k <= HALO_ISLANDS; k++) {
        bool v = f->v[k] != 0;
        snprintf(key, sizeof key, "fx.halo.%s", fx_info[FX_HALO].value[k].id);
        if (toggle(ui_id("flag", i * 2 + k), cut_top(c, dp(20)), tr(key), &v)) { f->v[k] = v; changed = true; }
    }
    return changed;
}
