/* It is worked out at the size it is seen, once for each place and size of the canvas, so
   that it costs the same whatever is selected; and it does not move: a window where
   nothing happens is not drawn again. */
#include "canvas/ants.h"
#include "jobs/jobs.h"
#include "render/render.h"

#define DASH 5

typedef struct { const Cover *c; int w, h; int *px, *py; u8 *in; u32 *out; float x, y; int cw, ch; } Work;       /* x, y: the corner; cw, ch: of the canvas; px and py, only when the view is straight */

static u32 tex, epoch, rev;
static struct { const Cover *of; View view; LONG made; } last;
static Rect place;

/* One more at each side than what is seen. */
static void look(int y, void *ctx)
{
    const Work *w = ctx;
    u8 *o = w->in + (size_t)y * (size_t)(w->w + 2);
    if (!w->px) {
        int kx = 1 << 30, ky = 0;
        const u8 *k = NULL;
        for (int x = 0; x < w->w + 2; x++) {
            float sx = w->x + (float)x - .5f, sy = w->y + (float)y - .5f;
            int px = (int)floorf(view_back_x(sx, sy)), py = (int)floorf(view_back_y(sx, sy));
            if (px < 0 || py < 0 || px >= w->cw || py >= w->ch) { o[x] = 0; continue; }
            if (px >> 8 != kx || py >> 8 != ky) { kx = px >> 8; ky = py >> 8; k = cover_tile(w->c, kx, ky); }
            o[x] = k[(py & 255) * TILE + (px & 255)] >> 7;
        }
        return;
    }
    int py = w->py[y], ty = py >> 8, tx = 1 << 30;
    const u8 *k = NULL;
    for (int x = 0; x < w->w + 2; x++) {
        int px = w->px[x];
        if (px >> 8 != tx) { tx = px >> 8; k = cover_tile(w->c, tx, ty) + (py & 255) * TILE; }
        o[x] = k[px & 255] >> 7;
    }
}

static void edge(int y, void *ctx)
{
    const Work *w = ctx;
    size_t wide = (size_t)w->w + 2;
    const u8 *in_ = w->in + ((size_t)y + 1) * wide + 1;
    u32 *o = w->out + (size_t)y * (size_t)w->w;
    for (int x = 0; x < w->w; x++) {
        u8 l = in_[x - 1], r = in_[x + 1], t = *(in_ + x - wide), b = in_[(size_t)x + wide];
        if (!in_[x] || (l & r & t & b)) { o[x] = 0; continue; }
        /* counted along the edge: on one that goes up, x + y would always be the same */
        int along = (!l && !t) || (!r && !b) ? x - y + w->h : x + y;
        o[x] = along / DASH & 1 ? 0xFF000000 : 0xFFFFFFFF;
    }
}

void ants_draw(const Canvas *c)
{
    const View *v = &view_now;
    int b[4];
    if (!c->selected) { last.of = NULL; return; }
    LONG made = c->selected->thumb.rev;         /* never the same for two of them */
    if (last.of != c->selected || last.made != made || memcmp(&last.view, v, sizeof *v) || epoch != texture_epoch()) {
        last.of = c->selected;
        last.view = *v;
        last.made = made;
        epoch = texture_epoch();
        place = (Rect){ 0 };
        if (!cover_bounds(c->selected, b)) return;
        Rect r = { 1e9f, 1e9f, -1e9f, -1e9f };
        for (int i = 0; i < 4; i++) {
            float x = view_x(b[i & 1 ? 2 : 0], b[i & 2 ? 3 : 1]), y = view_y(b[i & 1 ? 2 : 0], b[i & 2 ? 3 : 1]);
            r = (Rect){ fmin2(r.x0, floorf(x) - 1), fmin2(r.y0, floorf(y) - 1), fmax2(r.x1, ceilf(x) + 1), fmax2(r.y1, ceilf(y) + 1) };
        }
        r = rect_and(r, v->box);
        r = (Rect){ floorf(r.x0), floorf(r.y0), ceilf(r.x1), ceilf(r.y1) };
        if (rect_empty(r)) return;
        Work w = { .c = c->selected, .w = (int)rect_w(r), .h = (int)rect_h(r), .x = r.x0, .y = r.y0, .cw = c->w, .ch = c->h };
        size_t all = ((size_t)w.w + 2) * ((size_t)w.h + 2);
        if (!v->angle) w.px = mem_alloc((size_t)(w.w + w.h + 4) * sizeof *w.px);
        w.py = w.px ? w.px + w.w + 2 : NULL;
        w.in = mem_alloc(all);
        w.out = mem_alloc((size_t)w.w * (size_t)w.h * sizeof *w.out);
        for (int x = 0; w.px && x < w.w + 2; x++) w.px[x] = (int)floorf(view_back_x(r.x0 + (float)x - .5f, 0));
        for (int y = 0; w.px && y < w.h + 2; y++) w.py[y] = (int)floorf(view_back_y(0, r.y0 + (float)y - .5f));
        jobs_for(w.h + 2, look, &w);
        jobs_for(w.h, edge, &w);
        if (!tex) tex = texture_new();
        texture_set(tex, w.w, w.h, 1, w.out);
        rev++;
        place = r;
        mem_free(w.px);
        mem_free(w.in);
        mem_free(w.out);
    }
    if (!rect_empty(place)) draw_image(place, (Rect){ 0, 0, 1, 1 }, tex, rev, true);
}

void ants_line(float x0, float y0, float x1, float y1, float *along)
{
    float len = hypotf(x1 - x0, y1 - y0), dash = dp(DASH), at = 0;
    while (at < len) {
        float k = floorf((*along + at) / dash + 1e-3f), to = fmin2(len, (k + 1) * dash - *along);
        if (to <= at) to = at + dash;
        draw_line(x0 + (x1 - x0) * at / len, y0 + (y1 - y0) * at / len, x0 + (x1 - x0) * fmin2(to, len) / len, y0 + (y1 - y0) * fmin2(to, len) / len, 1, (int)k & 1 ? 0xFF000000 : 0xFFFFFFFF);
        at = to;
    }
    *along += len;
}
