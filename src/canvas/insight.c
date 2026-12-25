#include "canvas/insight.h"
#include "doc/paint.h"
#include "jobs/jobs.h"
#include "platform/clock.h"

#define PAUSE .12               /* seconds between two studies: it is for looking at, not for drawing */

Insight insight;
const char *const insight_ids[INSIGHTS] = { "weight", "lines", "colors" };
const u32 insight_way[FLOWS] = { 0xFF00A888, 0xFF338CED, 0xFFE76624 };      /* they are told apart by everybody */

/* ---- the study ---- */

typedef struct { const void *surface; u64 revs; u32 canvas, paper; int w, h, mode, print; double aspect; } Key;
typedef struct { Key key; Study *study; } Asked;

static Asked last;
static u32 serial;
static bool waiting;
static double came_at;

static Key key_of(const Canvas *c)
{
    const Project *p = project_current();
    Key k;
    memset(&k, 0, sizeof k);
    k.surface = c->surface;
    for (int i = 0; i < c->surface->n; i++) k.revs += (u32)c->surface->tiles[i].rev;
    k.canvas = c->id;
    k.paper = c->paper;
    k.w = c->w;
    k.h = c->h;
    k.mode = p->mode;
    k.print = p->print;
    k.aspect = p->aspect;
    return k;
}

static void arrived(void *arg)
{
    Asked *a = arg;
    waiting = false;
    came_at = clock_now();
    if (a->study) {
        study_free(last.study);
        last = *a;
        serial++;
    }
    mem_free(a);
    ui_dirty_all();
}

static void job(Project *p, void *arg)
{
    Asked *a = arg;
    int i = p ? project_find(p, a->key.canvas) : -1;
    if (i >= 0) a->study = study_new(p, p->canvas.v[i]);
    project_free(p);
    jobs_to_ui(arrived, a);
}

const Study *insight_study(const Canvas *c)
{
    Key k = key_of(c);
    if (memcmp(&k, &last.key, sizeof k)) {
        double left = came_at + PAUSE - clock_now();
        if (waiting) { }
        else if (left > 0) ui_wake_after(left);
        else {
            Asked *a = mem_alloc(sizeof *a);
            a->key = k;
            waiting = true;
            paint_freeze(job, a);
        }
    }
    return last.key.canvas == c->id ? last.study : NULL;
}

void insight_toggle(InsightKind k)
{
    bool same = insight.over && insight.kind == (int)k;
    insight.kind = (int)k;
    insight.over = !same;
    ui_dirty_all();
}

/* ---- as pictures ---- */

static struct { u32 tex, serial, epoch, rev, tone; int kind; } shown;

/* From dark and cold to light and warm, always lighter; what weighs nothing only darkens a bit. */
static u32 heat(float v)
{
    static const float stop[5][4] = { { 14, 12, 28, .62f }, { 70, 28, 104, .7f }, { 178, 48, 84, .74f }, { 238, 118, 44, .82f }, { 252, 228, 150, .9f } };
    float at = fclamp(v, 0, 1) * 4;
    int i = imin(3, (int)at);
    float k = at - (float)i, a = stop[i][3] + (stop[i + 1][3] - stop[i][3]) * k;
    u32 out = (u32)(a * 255 + .5f);
    for (int c = 0; c < 3; c++) out = out << 8 | (u32)((stop[i][c] + (stop[i + 1][c] - stop[i][c]) * k) * a + .5f);
    return out;
}

static u32 fade(u32 rgb, float a)
{
    u32 out = (u32)(a * 255 + .5f);
    for (int sh = 16; sh >= 0; sh -= 8) out = out << 8 | (u32)((float)(rgb >> sh & 255) * a + .5f);
    return out;
}

/* The nearest one there is to the colour that is looked for, as each study finds them anew. */
static int looked_for(const Colors *c)
{
    int best = -1;
    float least = .12f, want[3];
    if (!insight.tone) return -1;
    oklab_of(insight.tone, want);
    for (int i = 0; i < c->n; i++) {
        const float *l = c->tone[i].lab;
        float d = hypotf(hypotf(l[0] - want[0], l[1] - want[1]), l[2] - want[2]);
        if (d < least) { least = d; best = i; }
    }
    return best;
}

static void refresh(const Study *s)
{
    if (shown.tex && shown.serial == serial && shown.epoch == texture_epoch() && shown.kind == insight.kind && shown.tone == insight.tone) return;
    int w = s->weight.w, h = s->weight.h;
    u32 *px = mem_alloc((size_t)w * (size_t)h * sizeof *px);
    if (insight.kind == INSIGHT_WEIGHT) for (int i = 0; i < w * h; i++) px[i] = heat(s->weight.map[i]);
    else {
        u32 of[TONES + 1] = { 0 };
        int one = looked_for(&s->colors);
        for (int i = 0; i < s->colors.n; i++) of[i] = one < 0 ? fade(s->colors.tone[i].rgb, 1) : i == one ? 0 : fade(0x101010, .86f);
        if (one >= 0) of[TONES] = fade(0x101010, .86f);
        for (int i = 0; i < w * h; i++) px[i] = of[s->colors.of[i]];
    }
    if (!shown.tex) shown.tex = texture_new();
    texture_set(shown.tex, w, h, 1, px);
    mem_free(px);
    shown.rev++;
    shown.serial = serial;
    shown.epoch = texture_epoch();
    shown.kind = insight.kind;
    shown.tone = insight.tone;
}

/* ---- */

static void stretch(float x0, float y0, float x1, float y1, float wide, u32 color)
{
    draw_line(x0, y0, x1, y1, wide + dp(1.5f), 0x90000000);
    draw_line(x0, y0, x1, y1, wide, color);
}

static void ring(float x, float y, float r, u32 color)
{
    draw_arc(x, y, r + 1, dp(3.5f), 0, 1, 0x90000000);
    draw_arc(x, y, r, dp(2), 0, 1, color);
}

static void dot(float x, float y, float r, u32 color)
{
    draw_rect((Rect){ x - r - 1, y - r - 1, x + r + 1, y + r + 1 }, r + 1, 0x90000000);
    draw_rect((Rect){ x - r, y - r, x + r, y + r }, r, color);
}

/* The middle, the centre of gravity, and where as much weight would leave it even. */
static void weight_marks(const Weight *w, const Canvas *c)
{
    if (!w->any) return;
    float mx = view_x(c->w / 2., c->h / 2.), my = view_y(c->w / 2., c->h / 2.), x = view_x(w->x * c->w, w->y * c->h), y = view_y(w->x * c->w, w->y * c->h);
    float ox = 2 * mx - x, oy = 2 * my - y;
    if (hypotf(x - mx, y - my) > dp(6)) {
        stretch(mx, my, x, y, dp(2), 0xFFFFFFFF);
        ring(ox, oy, dp(9), 0xFFFFFFFF);
        draw_line(ox - dp(4), oy, ox + dp(4), oy, dp(1.5f), 0xFFFFFFFF);
        draw_line(ox, oy - dp(4), ox, oy + dp(4), dp(1.5f), 0xFFFFFFFF);
    }
    dot(mx, my, dp(2.5f), 0xFFFFFFFF);
    dot(x, y, dp(7), theme.accent);
}

static void strokes(const Lines *l, const Canvas *c)
{
    float most = l->v.n ? l->v.v[0].strength : 1, px = view_x(l->x * c->w, l->y * c->h), py = view_y(l->x * c->w, l->y * c->h);
    for (int i = l->v.n - 1; i >= 0; i--) {
        const Stroke *s = &l->v.v[i];
        float x0 = view_x(s->x0 * c->w, s->y0 * c->h), y0 = view_y(s->x0 * c->w, s->y0 * c->h), x1 = view_x(s->x1 * c->w, s->y1 * c->h), y1 = view_y(s->x1 * c->w, s->y1 * c->h);
        if (l->meet && s->aims) { bool from = hypotf(x0 - px, y0 - py) < hypotf(x1 - px, y1 - py); draw_line(from ? x0 : x1, from ? y0 : y1, px, py, 1, 0x70FFFFFF); }
        stretch(x0, y0, x1, y1, dp(1.5f) + dp(3) * sqrtf(s->strength / most), insight_way[s->way]);
    }
    if (l->meet) { ring(px, py, dp(10), 0xFFFFFFFF); dot(px, py, dp(2.5f), 0xFFFFFFFF); }
}

void insight_draw(const Canvas *c)
{
    if (!insight.over && !insight.watched) return;
    const Study *s = insight_study(c);
    if (!s || !insight.over) return;
    const View *v = &view_now;
    Turned page = { view_x(0, 0), view_y(0, 0), (float)c->w * v->zoom * v->ax, (float)c->h * v->zoom, v->c, v->s };
    if (insight.kind == INSIGHT_LINES) {
        draw_turned_rect(page, 0xA0101010);
        strokes(&s->lines, c);
        return;
    }
    refresh(s);
    draw_turned_image(page, 1, 1, shown.tex, shown.rev, insight.kind == INSIGHT_COLORS, 0, 0);
    if (insight.kind == INSIGHT_WEIGHT) weight_marks(&s->weight, c);
}
