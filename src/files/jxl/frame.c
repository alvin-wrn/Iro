#include "files/jxl/frame.h"
#include "jobs/jobs.h"
#include "platform/win.h"

/* ---- its header ---- */

static Mix mix_read(Bits *b, int extras, bool partial)
{
    Mix m = { (int)bits_pick(b, 0, 0, 1, 0, 2, 0, 3, 2), 0, 0, false };
    bool alpha = extras && (m.how == MIX_OVER || m.how == MIX_ADD_ALPHA);
    if (alpha) m.alpha = (int)bits_pick(b, 0, 0, 1, 0, 2, 0, 3, 3);
    if (alpha || m.how == MIX_TIMES) m.clamp = bits_get(b, 1);
    if (m.how != MIX_REPLACE || partial) m.source = (int)bits_get(b, 2);
    if (m.how > MIX_TIMES || (alpha && m.alpha >= extras)) b->over = true;
    return m;
}

static void smooth_read(Frame *f, Bits *b)
{
    f->soft = true;
    f->edges = 2;
    for (int c = 0; c < 3; c++) { f->soft_w[c][0] = .115169525f; f->soft_w[c][1] = .061248592f; }
    for (int i = 0; i < 8; i++) f->sharp[i] = (float)i / 7;
    f->edge_scale[0] = 40; f->edge_scale[1] = 5; f->edge_scale[2] = 3.5f;
    f->edge_quant = .46f; f->edge_first = .9f; f->edge_last = 6.5f; f->edge_border = 2 / 3.f; f->edge_exact = 1;
    if (bits_get(b, 1)) return;
    if ((f->soft = bits_get(b, 1)) && bits_get(b, 1))
        for (int c = 0; c < 3; c++) { for (int i = 0; i < 2; i++) f->soft_w[c][i] = half_read(b); if (fabsf(1 + 4 * (f->soft_w[c][0] + f->soft_w[c][1])) < 1e-4f) b->over = true; }
    f->edges = (int)bits_get(b, 2);
    if (f->edges) {
        if (!f->exact && bits_get(b, 1)) for (int i = 0; i < 8; i++) f->sharp[i] = half_read(b);
        if (bits_get(b, 1)) { for (int i = 0; i < 3; i++) f->edge_scale[i] = half_read(b); half_read(b); half_read(b); }
        if (bits_get(b, 1)) {
            if (!f->exact) f->edge_quant = half_read(b);
            f->edge_first = half_read(b); f->edge_last = half_read(b); f->edge_border = half_read(b);
        }
        if (f->exact) { f->edge_exact = half_read(b); if (f->edge_exact < 1e-8f) b->over = true; }
    }
    more_skip(b);
}

static bool parts_read(Frame *f, Bits *b)
{
    int n = f->one ? 1 : 2 + f->lgroups + f->groups * f->passes;
    u32 *order = NULL;
    if (bits_get(b, 1)) {
        Codes c;
        Reader r;
        if (!codes_read(b, 8, &c)) { codes_free(&c); return false; }
        reader_start(&r, &c, b, 0);
#define CONTEXT(v) imin(7, (v) ? log2_down(v) + 1 : 0)
        u32 end = reader_get(&r, CONTEXT((u32)n)), last = 0;
        bool ok = end <= (u32)n;
        order = mem_alloc((size_t)n * sizeof *order);
        for (int i = 0; i < n; i++) order[i] = (u32)i;
        for (u32 i = 0; i < end && ok; i++) {
            last = reader_get(&r, CONTEXT(last));
            if (last >= (u32)n - i) { ok = false; break; }
            u32 v = order[i + last];
            memmove(order + i + 1, order + i, last * sizeof *order);
            order[i] = v;
        }
        reader_end(&r);
        codes_free(&c);
        if (!ok || b->over) { mem_free(order); return false; }
    }
    bits_get(b, b->n & 7);
    Part *p = mem_alloc((size_t)n * sizeof *p);
    size_t at = 0;
    for (int i = 0; i < n; i++) { p[i].at = at; p[i].n = bits_pick(b, 0, 10, 1024, 14, 17408, 22, 4211712, 30); at += p[i].n; }
    bits_get(b, b->n & 7);
    f->part = order ? mem_alloc((size_t)n * sizeof *p) : p;
    if (order) { for (int i = 0; i < n; i++) f->part[i] = p[order[i]]; mem_free(p); mem_free(order); }
    f->data = b->p - b->n / 8;
    f->size = at;
    return !b->over && at <= (size_t)(b->end - f->data);
}

bool frame_open(Frame *f, const Head *im, Bits *b, int w, int h)
{
    static const u8 across[4] = { 0, 1, 1, 0 }, down[4] = { 0, 1, 0, 1 };
    *f = (Frame){ .im = im, .up = 1, .group_side = 1, .passes = 1, .xq = 3, .bq = 2, .last = true, .w = w, .h = h };
    f->extra_up = mem_alloc((size_t)(im->extras + 1) * sizeof(int));
    f->extra_mix = mem_alloc((size_t)(im->extras + 1) * sizeof(Mix));
    for (int i = 0; i < im->extras; i++) f->extra_up[i] = 1 << im->extra[i].shift;
    if (bits_get(b, 1)) {
        f->soft = true;
        Bits yes = { .v = 1, .n = 8 };
        smooth_read(f, &yes);
    } else {
        f->type = (int)bits_get(b, 2);
        f->exact = bits_get(b, 1);
        f->flags = long_read(b);
        if (!im->xyb) f->ycc = bits_get(b, 1);
        if (!im->xyb) f->xq = 2;
        if (!(f->flags & FLAG_LF_FRAME)) {
            if (f->ycc) {
                int m[3], a = 0, d = 0;
                for (int c = 0; c < 3; c++) { m[c] = (int)bits_get(b, 2); a = imax(a, across[m[c]]); d = imax(d, down[m[c]]); }
                for (int c = 0; c < 3; c++) { f->hs[c] = a - across[m[c]]; f->vs[c] = d - down[m[c]]; }
            }
            f->up = 1 << bits_get(b, 2);
            for (int i = 0; i < im->extras; i++) { f->extra_up[i] = 1 << (bits_get(b, 2) + (u32)im->extra[i].shift); if (f->extra_up[i] < f->up || f->extra_up[i] > 8) return false; }
        }
        if (f->exact) f->group_side = (int)bits_get(b, 2);
        else if (im->xyb) { f->xq = (int)bits_get(b, 3); f->bq = (int)bits_get(b, 3); }
        if (f->type != FRAME_KEPT && (f->passes = (int)bits_pick(b, 1, 0, 2, 0, 3, 0, 4, 3)) > 1) {
            f->downs = (int)bits_pick(b, 0, 0, 1, 0, 2, 0, 3, 1);
            if (f->passes > 11 || f->downs > 4) return false;
            for (int i = 0; i < f->passes - 1; i++) f->shift[i] = (int)bits_get(b, 2);
            for (int i = 0; i < f->downs; i++) f->down[i] = (int)bits_get(b, 2);
            for (int i = 0; i < f->downs; i++) f->down_last[i] = (int)bits_pick(b, 0, 0, 1, 0, 2, 0, 0, 3);
        }
        if (f->type == FRAME_LF) f->level = 1 + (int)bits_get(b, 2);
        else if ((f->crop = bits_get(b, 1))) {
#define SIDE() bits_pick(b, 0, 8, 256, 11, 2304, 14, 18688, 30)
            if (f->type != FRAME_KEPT) { f->x0 = signed_of(SIDE()); f->y0 = signed_of(SIDE()); }
            f->w = (int)SIDE();
            f->h = (int)SIDE();
            if (f->w < 1 || f->h < 1 || f->w > 1 << 16 || f->h > 1 << 16 || abs(f->x0) > 1 << 20 || abs(f->y0) > 1 << 20) return false;
            f->partial = f->x0 > 0 || f->y0 > 0 || f->x0 + f->w < w || f->y0 + f->h < h;
        }
        bool shown = f->type == FRAME_SHOWN || f->type == FRAME_SKIPPED;
        f->last = false;
        if (shown) {
            f->mix = mix_read(b, im->extras, f->partial);
            for (int i = 0; i < im->extras; i++) f->extra_mix[i] = mix_read(b, im->extras, f->partial);
            if (im->moves) { f->duration = bits_pick(b, 0, 0, 1, 0, 0, 8, 0, 32); if (im->timecodes) bits_get(b, 32); }
            f->last = bits_get(b, 1);
        }
        if (f->type != FRAME_LF && !f->last) f->save = (int)bits_get(b, 2);
        f->before = f->type == FRAME_LF;
        if (f->type == FRAME_KEPT || (shown && !f->last && (!f->duration || f->save) && f->mix.how == MIX_REPLACE && !f->partial)) f->before = bits_get(b, 1);
        for (int n = (int)bits_pick(b, 0, 0, 0, 4, 16, 5, 48, 10); n > 0; n--) bits_get(b, 8);
        smooth_read(f, b);
        more_skip(b);
    }
    if (b->over) return false;
    f->pw = (f->w + f->up - 1) / f->up;
    f->ph = (f->h + f->up - 1) / f->up;
    if (f->level) { int k = 1 << (3 * f->level); f->w = f->pw = (f->pw + k - 1) / k; f->h = f->ph = (f->ph + k - 1) / k; }
    f->gdim = 128 << f->group_side;
    f->gx = (f->pw + f->gdim - 1) / f->gdim;
    f->gy = (f->ph + f->gdim - 1) / f->gdim;
    f->groups = f->gx * f->gy;
    f->lgx = (f->pw + f->gdim * 8 - 1) / (f->gdim * 8);
    f->lgy = (f->ph + f->gdim * 8 - 1) / (f->gdim * 8);
    f->lgroups = f->lgx * f->lgy;
    f->one = f->groups == 1 && f->passes == 1;
    return parts_read(f, b);
}

void frame_free(Frame *f)
{
    vardct_free(f);
    patches_free(f->patches);
    f->patches = NULL;
    guide_tree_free(&f->tree);
    planes_free(&f->px);
    for (int c = 0; c < 3; c++) plane_free(&f->color[c]);
    for (int i = 0; f->extra && i < f->im->extras; i++) plane_free(&f->extra[i]);
    mem_free(f->extra);
    mem_free(f->extra_up);
    mem_free(f->extra_mix);
    mem_free(f->part);
    mem_free(f->sigma);
    f->extra = NULL; f->extra_up = NULL; f->extra_mix = NULL; f->part = NULL; f->sigma = NULL;
}

/* ---- its parts ---- */

static Bits *part(Frame *f, int i, Bits *own)
{
    if (f->one) return &f->all;
    *own = (Bits){ .p = f->data + f->part[i].at, .end = f->data + f->part[i].at + f->part[i].n };
    return own;
}

static void fail(Frame *f) { InterlockedExchange(&f->bad, 1); }

/* What of the exact channels falls in one zone. */
static bool zone_read(Frame *f, Bits *b, int x0, int y0, int side, int least, int most, int id)
{
    Planes p = { .bits = f->px.bits };
    int from = f->px.meta, n = 0;
    while (from < f->px.n && f->px.v[from].w <= f->gdim && f->px.v[from].h <= f->gdim) from++;
    int *which = mem_alloc((size_t)(f->px.n + 1) * sizeof *which);
    bool ok = true;
    for (int i = from; i < f->px.n && ok; i++) {
        const Channel *c = &f->px.v[i];
        int s = imin(c->hs, c->vs);
        if (s < least || s > most) continue;
        int x = x0 >> c->hs, y = y0 >> c->vs, w = imin(side >> c->hs, c->w - x), h = imin(side >> c->vs, c->h - y);
        if (w < 1 || h < 1) continue;
        which[n++] = i;
        ok = planes_add(&p, w, h, c->hs, c->vs);
    }
    ok = ok && (!n || (planes_read(&p, b, &f->tree, id, 1 << 30) && planes_undo(&p) && p.n == n));
    for (int i = 0; i < n && ok; i++) {
        const Channel *c = &f->px.v[which[i]], *q = &p.v[i];
        for (int y = 0; y < q->h; y++) memcpy(c->px + (size_t)((y0 >> c->vs) + y) * (size_t)c->w + (x0 >> c->hs), q->px + (size_t)y * (size_t)q->w, (size_t)q->w * 4);
    }
    mem_free(which);
    planes_free(&p);
    return ok;
}

static void lf_group(int g, void *ctx)
{
    Frame *f = ctx;
    Bits own, *b = part(f, 1 + g, &own);
    int side = f->gdim * 8;
    if (f->bad) return;
    if ((!f->exact && !vardct_lf(f, b, g)) || !zone_read(f, b, g % f->lgx * side, g / f->lgx * side, side, 3, 1000, 1 + f->lgroups + g) || (!f->exact && !vardct_blocks(f, b, g))) fail(f);
}

static void hf_group(int g, void *ctx)
{
    Frame *f = ctx;
    if (f->bad) return;
    void *numbers = f->exact ? NULL : vardct_group();
    int least = 3, most = 2;
    for (int p = 0; p < f->passes; p++) {
        Bits own, *b = part(f, 2 + f->lgroups + p * f->groups + g, &own);
        for (int i = 0; i < f->downs; i++) if (p == f->down_last[i]) least = f->down[i];
        if (p == f->passes - 1) least = 0;
        if (!f->bad && ((numbers && !vardct_coefs(f, b, g, p, numbers))
            || !zone_read(f, b, g % f->gx * f->gdim, g / f->gx * f->gdim, f->gdim, least, most, 1 + 3 * f->lgroups + 17 + f->groups * p + g))) fail(f);
        most = least - 1;
    }
    if (numbers) vardct_pixels(f, g, numbers);
}

/* ---- numbers into light ---- */

typedef struct { const Channel *c, *light; Plane *to; float k; Depth depth; } Into;

static float real(u32 v, Depth d)
{
    if (d.bits == 32 && d.power == 8) { float f; memcpy(&f, &v, 4); return f; }
    int m = d.bits - d.power - 1, e = (int)(v >> m & ((1u << d.power) - 1));
    float f = (float)(v & ((1u << m) - 1));
    f = ldexpf(e ? f + (float)(1u << m) : f, imax(e, 1) - (1 << (d.power - 1)) + 1 - m);
    return v >> (d.bits - 1) & 1 ? -f : f;
}

static void into_row(int y, void *ctx)
{
    const Into *t = ctx;
    const i32 *s = t->c->px + (size_t)y * (size_t)t->c->w, *l = t->light ? t->light->px + (size_t)y * (size_t)t->c->w : NULL;
    float *o = t->to->p + y * t->to->stride;
    if (t->depth.real) for (int x = 0; x < t->c->w; x++) o[x] = real((u32)s[x], t->depth);
    else if (l) for (int x = 0; x < t->c->w; x++) o[x] = ((float)s[x] + (float)l[x]) * t->k;
    else for (int x = 0; x < t->c->w; x++) o[x] = (float)s[x] * t->k;
}

static bool into(const Channel *c, const Channel *lit, Plane *to, float k, Depth d)
{
    Into t = { c, lit, to, k, d };
    if (!plane_new(to, (c->w + 7) & ~7, (c->h + 7) & ~7)) return false;
    jobs_for(c->h, into_row, &t);
    return true;
}

static float unit(Depth d) { return (float)(1 / (pow(2, d.bits) - 1)); }

/* Of what comes in the first part, patches and strokes are read by whoever puts them. */
bool frame_pixels(Frame *f)
{
    const Head *im = f->im;
    Bits own, *b;
    dct_start();
    f->all = (Bits){ .p = f->data, .end = f->data + f->size };
    b = part(f, 0, &own);
    if ((f->flags & FLAG_PATCHES) && !(f->patches = patches_read(f, b))) return false;
    if (f->flags & FLAG_SPLINES) return false;
    if (f->flags & FLAG_NOISE) for (int i = 0; i < 8; i++) bits_get(b, 10);        /* its grain is not put */
    static const float step[3] = { 1 / 4096.f, 1 / 512.f, 1 / 256.f };
    memcpy(f->lf_step, step, sizeof step);
    if (!bits_get(b, 1)) for (int c = 0; c < 3; c++) f->lf_step[c] = half_read(b) / 128;
    if (!f->exact && !vardct_open(f, b)) return false;
    if (bits_get(b, 1) && !guide_tree_read(b, &f->tree)) return false;
    f->px.bits = im->depth.bits;
    f->colors = !f->exact ? 0 : im->grey && !im->xyb && !f->ycc ? 1 : 3;
    for (int c = 0; c < f->colors; c++) if (!planes_add(&f->px, (f->pw + (1 << f->hs[c]) - 1) >> f->hs[c], (f->ph + (1 << f->vs[c]) - 1) >> f->vs[c], f->hs[c], f->vs[c])) return false;
    for (int i = 0; i < im->extras; i++) {
        int k = f->extra_up[i], s = log2_down((u32)k) - log2_down((u32)f->up);
        if (!planes_add(&f->px, (f->w + k - 1) / k, (f->h + k - 1) / k, s, s)) return false;
    }
    if (!planes_read(&f->px, b, &f->tree, 0, f->gdim)) return false;
    if (!f->exact) for (int c = 0; c < 3; c++) if (!plane_new(&f->color[c], ((f->pw + 15) & ~7) + 8, ((f->ph + 15) & ~7) + 8)) return false;
    f->sw = (f->pw + 7) / 8 + 1;
    f->sigma = f->edges ? mem_alloc((size_t)f->sw * (size_t)((f->ph + 7) / 8 + 1) * sizeof(float)) : NULL;

    if (f->one) lf_group(0, f); else jobs_for(f->lgroups, lf_group, f);
    if (f->bad) return false;
    if (!f->exact) { b = part(f, 1 + f->lgroups, &own); if (!vardct_lf_done(f) || !vardct_hf(f, b)) return false; }
    if (f->one) hf_group(0, f); else jobs_for(f->groups, hf_group, f);
    vardct_free(f);
    if (f->bad || !planes_undo(&f->px) || f->px.n != f->colors + im->extras) return false;

    const Channel *c = f->px.v;
    if (f->colors && im->xyb) {
        Depth whole = { 0 };
        if (!into(&c[1], NULL, &f->color[0], f->lf_step[0], whole) || !into(&c[0], NULL, &f->color[1], f->lf_step[1], whole) || !into(&c[2], &c[0], &f->color[2], f->lf_step[2], whole)) return false;
    } else for (int i = 0; i < 3 && f->colors; i++) if (!into(&c[imin(i, f->colors - 1)], NULL, &f->color[i], unit(im->depth), im->depth)) return false;
    f->extra = mem_alloc((size_t)(im->extras + 1) * sizeof *f->extra);
    for (int i = 0; i < im->extras; i++) if (!into(&c[f->colors + i], NULL, &f->extra[i], unit(im->extra[i].depth), im->extra[i].depth)) return false;
    planes_free(&f->px);
    if (f->edges && f->exact) for (int i = 0; i < f->sw * ((f->ph + 7) / 8 + 1); i++) f->sigma[i] = -1.1715728752538099024f / f->edge_exact;
    return filter_chroma(f) && (!f->soft || filter_soft(f)) && (!f->edges || filter_edges(f));
}
