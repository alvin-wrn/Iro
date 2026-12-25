#include "tools/tip_editor.h"
#include "i18n/lang.h"
#include "ui/widgets.h"

#define HIGH 104.f
#define FINE 2                  /* the pictures are made this much larger, and seen smooth */

typedef struct { u32 tex[2], rev, epoch, surface; int w, h; BrushTip of; } Seen;
static struct { int point; float dx, dy; } held = { .point = -1 };

static float look(const float *table, float x)
{
    float k = fclamp(x, 0, 1) * TIP_TABLE;
    int i = imin((int)k, TIP_TABLE - 1);
    return table[i] + (table[i + 1] - table[i]) * (k - (float)i);
}

/* The curve with what is under it, and the tip as it would be painted. */
static void pictures(Rect graph, Rect round_, int id, const BrushTip *t, float pad)
{
    static Seen all[2];
    Seen *s = &all[id];
    int w = (int)rect_w(graph) * FINE, h = (int)rect_h(graph) * FINE, d = (int)rect_w(round_) * FINE;
    if (!s->tex[0] || s->w != w || s->h != h || s->epoch != texture_epoch() || s->surface != theme.raised || memcmp(&s->of, t, sizeof *t)) {
        float table[TIP_TABLE + 1], line = dp(1.5f) * FINE / 2, p = pad * FINE;
        u32 *px = mem_alloc((size_t)imax(w * h, d * d) * sizeof *px);
        tip_table(t, table);
        for (int x = 0; x < w; x++) {
            float at = ((float)x + .5f - p) / ((float)w - 2 * p), high = (float)h - 2 * p;
            float half = .5f / ((float)w - 2 * p), y = p + (1 - look(table, at)) * high;
            float y0 = p + (1 - look(table, at - half)) * high, y1 = p + (1 - look(table, at + half)) * high;
            float thin = sqrtf(1 + (y1 - y0) * (y1 - y0)), reach = fabsf(y1 - y0) / 2;
            bool inside = at >= 0 && at <= 1;
            for (int k = 0; k < h; k++) {
                float off = (float)k + .5f - y, on = inside ? fclamp(line - fmin2(fabsf(off) / thin, fmax2(0, fabsf(off - ((y0 + y1) / 2 - y)) - reach)) + .5f, 0, 1) : 0, under = inside && (float)k < (float)h - p ? fclamp(off + .5f, 0, 1) : 0;
                px[k * w + x] = color_mix(color_mix(theme.raised, theme.accent, .22f * under), theme.accent, on);
            }
        }
        for (int k = 0; k < 2; k++) if (!s->tex[k]) s->tex[k] = texture_new();
        s->rev++;
        texture_set(s->tex[0], w, h, 1, px);
        float r = (float)d / 2 - dp(4) * FINE;
        for (int y = 0; y < d; y++) for (int x = 0; x < d; x++) {
            float q = hypotf((float)x + .5f - (float)d / 2, (float)y + .5f - (float)d / 2);
            px[y * d + x] = color_mix(theme.raised, theme.text, look(table, q / r) * fclamp(r + .5f - q, 0, 1));
        }
        texture_set(s->tex[1], d, d, 1, px);
        mem_free(px);
        s->w = w;
        s->h = h;
        s->epoch = texture_epoch();
        s->surface = theme.raised;
        s->of = *t;
    }
    draw_image(graph, (Rect){ 0, 0, 1, 1 }, s->tex[0], s->rev, false);
    draw_image(round_, (Rect){ 0, 0, 1, 1 }, s->tex[1], s->rev, false);
}

static int under(const BrushTip *t, Rect b)
{
    float best = dp(10);
    int hit = -1;
    for (int i = 0; i < t->n; i++) {
        float d = hypotf(b.x0 + t->at[i][0] * rect_w(b) - in.x, b.y1 - t->at[i][1] * rect_h(b) - in.y);
        if (d < best) { best = d; hit = i; }
    }
    return hit;
}

void tip_editor(Rect *r, int id, BrushTip *t)
{
    const char *names[TIP_SHAPES + 1];
    char key[24];
    for (int i = 0; i < TIP_SHAPES; i++) { snprintf(key, sizeof key, "tip.%s", tip_ids[i]); names[i] = tr(key); }
    names[TIP_SHAPES] = tr("tip.own");
    int which = tip_which(t), now = which < 0 ? TIP_SHAPES : which;
    if (dropdown(ui_id("tip shape", id), labelled(r, tr("tip"), 76), names, which < 0 ? TIP_SHAPES + 1 : TIP_SHAPES, NULL, &now) && now < TIP_SHAPES) *t = tip_like((TipShape)now);
    cut_top(r, dp(ROW_GAP));
    Rect row = cut_top(r, dp(HIGH)), round_ = cut_right(&row, fmin2(rect_h(row), floorf(rect_w(row) * .4f)));
    round_ = rect(round_.x0, floorf((round_.y0 + round_.y1 - rect_w(round_)) / 2), rect_w(round_), rect_w(round_));
    cut_right(&row, dp(ROW_GAP));
    float pad = dp(8);
    Rect b = rect_inset(row, pad);
    u32 me = ui_id("tip", id);
    Act a = ui_act(me, row);
    if (a.pressed) {
        held.point = under(t, b);
        if (held.point < 0) held.point = tip_add(t, (in.x - b.x0) / rect_w(b), (b.y1 - in.y) / rect_h(b));
        if (held.point >= 0) {
            held.dx = b.x0 + t->at[held.point][0] * rect_w(b) - in.x;
            held.dy = b.y1 - t->at[held.point][1] * rect_h(b) - in.y;
        }
    }
    if (a.held && held.point >= 0 && held.point < t->n) tip_move(t, held.point, (in.x + held.dx - b.x0) / rect_w(b), (b.y1 - in.y - held.dy) / rect_h(b));
    if (a.menu) tip_remove(t, under(t, b));
    pictures(row, round_, id, t, pad);
    int hot = a.held ? held.point : a.hot ? under(t, b) : -1;
    for (int i = 0; i < t->n; i++) {
        float x = b.x0 + t->at[i][0] * rect_w(b), y = b.y1 - t->at[i][1] * rect_h(b), k = dp(i == hot ? 5 : 4);
        draw_rect((Rect){ x - k, y - k, x + k, y + k }, k, i == hot ? theme.text : theme.accent);
        k -= dp(1.5f);
        draw_rect((Rect){ x - k, y - k, x + k, y + k }, k, theme.raised);
    }
    if (a.hot && !a.held) { ui_set_cursor(hot >= 0 ? CURSOR_HAND : CURSOR_CROSS); if (hot < 0) ui_tip(me, row, tr("tip.hint")); }
    cut_top(r, dp(ROW_GAP));
}
