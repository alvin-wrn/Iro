/* Pieces of another frame put on this one, letters above all, and how layers mix. */
#include "files/jxl/frame.h"

enum { P_NONE, P_REPLACE, P_ADD, P_TIMES, P_OVER, P_UNDER, P_ADD_OVER, P_ADD_UNDER };

typedef struct { int how, alpha; bool clamp; } How;
typedef struct { int from, sx, sy, w, h, x, y; How *how; } Patch;
struct Patches { Patch *v; int n, each; };

void patches_free(Patches *p)
{
    if (!p) return;
    for (int i = 0; i < p->n; i++) mem_free(p->v[i].how);
    mem_free(p->v);
    mem_free(p);
}

Patches *patches_read(const Frame *f, Bits *b)
{
    Codes c;
    Reader r;
    if (!codes_read(b, 10, &c)) { codes_free(&c); return NULL; }
    reader_start(&r, &c, b, 0);
    Patches *p = mem_alloc(sizeof *p);
    int cap = 0;
    bool ok = true;
    p->each = f->im->extras + 1;
    u32 kinds = reader_get(&r, 0);
#define GET(k) (int)(reader_get(&r, k) & 0xFFFFFFF)
    for (u32 i = 0; i < kinds && ok; i++) {
        Patch q = { 0 };
        q.from = GET(1); q.sx = GET(3); q.sy = GET(3); q.w = GET(2) + 1; q.h = GET(2) + 1;
        int times = GET(7) + 1;
        if (q.from > 3) ok = false;
        for (int k = 0; k < times && ok; k++) {
            if (!k) { q.x = GET(4); q.y = GET(4); }
            else { i64 x = (i64)q.x + signed_of(reader_get(&r, 6)), y = (i64)q.y + signed_of(reader_get(&r, 6)); ok = x >= 0 && y >= 0 && x < 1 << 28 && y < 1 << 28; q.x = (int)x; q.y = (int)y; }
            q.how = mem_alloc((size_t)p->each * sizeof *q.how);
            for (int e = 0; e < p->each; e++) {
                How *h = &q.how[e];
                h->how = GET(5);
                if (h->how > P_ADD_UNDER) ok = false;
                if (h->how >= P_OVER && f->im->extras > 1) h->alpha = GET(8);
                if (h->how >= P_TIMES) h->clamp = GET(9) != 0;
                if (h->how >= P_OVER && h->alpha >= f->im->extras) ok = false;
            }
            if (p->n == cap) { cap = cap ? cap * 2 : 16; p->v = mem_realloc(p->v, (size_t)cap * sizeof *p->v); }
            p->v[p->n++] = q;
            ok = ok && !b->over && p->n < 1 << 22;
        }
    }
    reader_end(&r);
    codes_free(&c);
    if (!ok) { patches_free(p); return NULL; }
    return p;
}

/* One row of one channel. bg: what is there; fg: what is put; ba, fa: how opaque each
   one is, or NULL. self: this channel is the opacity itself. */
static void row(int how, bool clamp, bool self, bool premultiplied, const float *bg, const float *fg, const float *ba, const float *fa, float *o, int n)
{
    for (int x = 0; x < n; x++) {
        float b = bg[x], f = fg[x], a = fa ? clamp ? fclamp(fa[x], 0, 1) : fa[x] : 1, c = ba ? ba[x] : 1;
        switch (how) {
        case P_NONE: break;
        case P_REPLACE: b = f; break;
        case P_ADD: b += f; break;
        case P_TIMES: b *= clamp ? fclamp(f, 0, 1) : f; break;
        case P_UNDER: { float t = b; b = f; f = t; t = a; a = clamp && ba ? fclamp(c, 0, 1) : c; c = t; }  /* fall through */
        case P_OVER:
            if (self) b = 1 - (1 - a) * (1 - c);
            else if (premultiplied) b = f + b * (1 - a);
            else { float t = 1 - (1 - a) * (1 - c); b = t > 0 ? (f * a + b * c * (1 - a)) / t : 0; }
            break;
        case P_ADD_UNDER: if (self) b = f; else b = f + b * (clamp ? fclamp(c, 0, 1) : c); break;
        case P_ADD_OVER: if (!self) b += f * a; break;
        }
        o[x] = b;
    }
}

/* fg over the place x, y of bg, w x h of it, from sx, sy; all the channels at once. */
static void put(const Head *im, Plane *const *bg, const Plane *const *fg, const How *how, int x, int y, int sx, int sy, int w, int h)
{
    if (x < 0) { sx -= x; w += x; x = 0; }
    if (y < 0) { sy -= y; h += y; y = 0; }
    w = imin(w, bg[0]->w - x);
    h = imin(h, bg[0]->h - y);
    int n = 3 + im->extras;
    if (w < 1 || h < 1) return;
    float *t = mem_alloc((size_t)w * (size_t)n * sizeof *t);
    for (int j = 0; j < h; j++) {
        for (int c = 0; c < n; c++) {
            const How *q = &how[c < 3 ? 0 : c - 2];
            const float *ba = im->extras ? bg[3 + q->alpha]->p + (y + j) * bg[3 + q->alpha]->stride + x : NULL, *fa = im->extras ? fg[3 + q->alpha]->p + (sy + j) * fg[3 + q->alpha]->stride + sx : NULL;
            row(q->how, q->clamp, c == 3 + q->alpha, im->extras && im->extra[q->alpha].premultiplied, bg[c]->p + (y + j) * bg[c]->stride + x, fg[c]->p + (sy + j) * fg[c]->stride + sx, ba, fa, t + w * c, w);
        }
        for (int c = 0; c < n; c++) memcpy(bg[c]->p + (y + j) * bg[c]->stride + x, t + w * c, (size_t)w * sizeof *t);
    }
    mem_free(t);
}

bool patches_put(Frame *f, const Kept *kept)
{
    const Patches *p = f->patches;
    int n = 3 + f->im->extras;
    Plane **to = mem_alloc((size_t)n * sizeof *to);
    const Plane **from = mem_alloc((size_t)n * sizeof *from);
    bool ok = true;
    for (int c = 0; c < n; c++) { to[c] = c < 3 ? &f->color[c] : &f->extra[c - 3]; ok &= to[c]->w >= f->pw && to[c]->h >= f->ph; }
    for (int i = 0; i < p->n && ok; i++) {
        const Patch *q = &p->v[i];
        const Kept *k = &kept[q->from];
        if (!k->p || !k->before || q->sx + q->w > k->w || q->sy + q->h > k->h || q->x + q->w > f->pw || q->y + q->h > f->ph) { ok = false; break; }
        for (int c = 0; c < n; c++) from[c] = &k->p[c];
        put(f->im, to, from, q->how, q->x, q->y, q->sx, q->sy, q->w, q->h);
    }
    mem_free(to);
    mem_free((void *)from);
    return ok;
}

/* The frame f, already of its size, on canvas. */
void frame_mix(const Frame *f, Plane *canvas)
{
    static const u8 as[5] = { P_REPLACE, P_ADD, P_OVER, P_ADD_OVER, P_TIMES };
    int n = f->im->extras;
    Plane **to = mem_alloc((size_t)(n + 3) * sizeof *to);
    const Plane **from = mem_alloc((size_t)(n + 3) * sizeof *from);
    How *how = mem_alloc((size_t)(n + 1) * sizeof *how);
    for (int c = 0; c < n + 3; c++) { to[c] = &canvas[c]; from[c] = c < 3 ? &f->color[c] : &f->extra[c - 3]; }
    for (int i = 0; i <= n; i++) { const Mix *m = i ? &f->extra_mix[i - 1] : &f->mix; how[i] = (How){ as[m->how], m->alpha, m->clamp }; }
    if (!n && f->mix.how == MIX_OVER) how[0].how = P_REPLACE;
    put(f->im, to, from, how, f->x0, f->y0, 0, 0, f->w, f->h);
    mem_free(to);
    mem_free((void *)from);
    mem_free(how);
}
