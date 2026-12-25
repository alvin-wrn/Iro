/* JPEG XL: its box, if it has one, and its frames one on another up to the first that
   is to be seen. Without strokes (splines), and without the grain that may be added. */
#include "files/decoder.h"
#include "files/jxl/frame.h"
#include "jobs/jobs.h"

/* The picture itself may come in pieces. false: it was in one, *p and *n say where. */
static bool unbox(const u8 **p, size_t *n, StrBuf *own)
{
    const u8 *d = *p;
    size_t all = *n, at = 0;
    if (all < 12 || memcmp(d, "\0\0\0\x0CJXL ", 8)) return false;
    while (at + 8 <= all) {
        u64 size = get32b(d + at);
        size_t head = 8;
        if (size == 1 && at + 16 <= all) { size = (u64)get32b(d + at + 8) << 32 | get32b(d + at + 12); head = 16; }
        if (!size || size > all - at) size = all - at;
        if (size < head) break;
        const u8 *in_ = d + at + head;
        size_t len = (size_t)size - head;
        if (!memcmp(d + at + 4, "jxlc", 4)) { *p = in_; *n = len; return false; }
        if (!memcmp(d + at + 4, "jxlp", 4) && len > 4) { sb_add(own, (const char *)in_ + 4, len - 4); if (in_[0] & 0x80) break; }
        at += (size_t)size;
    }
    return true;
}

/* While it is being read each point takes some thirty bytes. */
#define MOST (1 << 28)
#define FITS(w, h) ((i64)(w) * (h) <= MOST)

typedef struct { Head h; Kept kept[4]; Plane lf[5][3]; Raw *out; const Plane *from; } Jxl;

static void kept_free(Kept *k, int n) { for (int c = 0; k->p && c < n; c++) plane_free(&k->p[c]); mem_free(k->p); memset(k, 0, sizeof *k); }

static Plane *planes_copy(const Plane *from, int n, int w, int h)
{
    Plane *p = mem_alloc((size_t)n * sizeof *p);
    for (int c = 0; c < n; c++) {
        if (!plane_new(&p[c], w, h)) { while (c-- > 0) plane_free(&p[c]); mem_free(p); return NULL; }
        for (int y = 0; from && y < h; y++) memcpy(p[c].p + y * p[c].stride, from[c].p + y * from[c].stride, (size_t)w * sizeof(float));
    }
    return p;
}

#define ROWS 32
static void bytes(int i, void *ctx)
{
    const Jxl *j = ctx;
    int alpha = -1, w = j->h.w;
    for (int e = 0; e < j->h.extras && alpha < 0; e++) if (j->h.extra[e].kind == EXTRA_ALPHA) alpha = e;
#define BYTE(v) (u32)((v) > 0 ? (v) < 1 ? (v) * 255 + .5f : 255 : 0)
    for (int y = i * ROWS; y < imin(j->h.h, (i + 1) * ROWS); y++) {
        const float *c[3], *a = alpha < 0 ? NULL : j->from[3 + alpha].p + y * j->from[3 + alpha].stride;
        for (int k = 0; k < 3; k++) c[k] = j->from[k].p + y * j->from[k].stride;
        u32 *o = j->out->px + (size_t)y * (size_t)w;
        for (int x = 0; x < w; x++) o[x] = argb(a ? BYTE(a[x]) : 255, BYTE(c[0][x]), BYTE(c[1][x]), BYTE(c[2][x]));
    }
}

/* Inks that are not one of the usual ones: they are seen as the colour they say. */
static void spots(const Head *h, Plane *p)
{
    for (int e = 0; e < h->extras; e++) if (h->extra[e].kind == EXTRA_SPOT)
        for (int y = 0; y < h->h; y++) for (int x = 0; x < h->w; x++) {
            float m = p[3 + e].p[y * p[3 + e].stride + x] * h->extra[e].spot[3];
            for (int c = 0; c < 3; c++) { float *o = p[c].p + y * p[c].stride + x; *o = m * h->extra[e].spot[c] + (1 - m) * *o; }
        }
}

/* 1: go on; 0: that was all; -1: it cannot be read. */
static int frame(Jxl *j, Bits *b)
{
    Frame f;
    const Head *h = &j->h;
    int n = 3 + h->extras, result = -1;
    bool ok = frame_open(&f, h, b, h->w, h->h) && FITS(f.w, f.h);
    if (ok && (f.flags & FLAG_LF_FRAME)) { f.lf = f.level < 4 ? j->lf[f.level] : NULL; ok = f.lf && f.lf->p; }
    ok = ok && frame_pixels(&f) && (!f.patches || patches_put(&f, j->kept));
    if (ok && f.type == FRAME_LF) {
        for (int c = 0; c < 3; c++) { Plane *l = &j->lf[f.level - 1][c]; plane_free(l); *l = f.color[c]; f.color[c].mem = NULL; }
        /* they are looked at by their size, not by the room they have */
        for (int c = 0; c < 3; c++) { j->lf[f.level - 1][c].w = f.pw; j->lf[f.level - 1][c].h = f.ph; }
        result = 1;
    } else if (ok) {
        for (int c = 0; c < 3 && ok; c++) ok = filter_bigger(h, &f.color[c], f.w, f.h, f.up);
        for (int i = 0; i < h->extras && ok; i++) ok = filter_bigger(h, &f.extra[i], f.w, f.h, f.extra_up[i]);
        if (ok && !f.before) { if (h->xyb) color_from_xyb(h, f.color); else if (f.ycc) color_from_ycc(f.color); }
        Plane *all = ok ? mem_alloc((size_t)n * sizeof *all) : NULL;
        bool shown = f.type != FRAME_KEPT;
        if (ok && shown && (f.crop || f.mix.how != MIX_REPLACE) && !f.before) {
            const Kept *k = &j->kept[f.mix.source];
            Plane *canvas = planes_copy(k->p && k->w == h->w && k->h == h->h ? k->p : NULL, n, h->w, h->h);
            mem_free(all);
            all = canvas;
            ok = all != NULL;
            if (ok) frame_mix(&f, all);
        } else if (ok) {
            for (int c = 0; c < n; c++) { Plane *q = c < 3 ? &f.color[c] : &f.extra[c - 3]; all[c] = *q; memset(q, 0, sizeof *q); }
        }
        if (ok) {
            result = 1;
            if (shown && (f.last || f.duration)) {
                if (f.before && h->xyb) color_from_xyb(h, all);
                spots(h, all);
                if (!h->xyb && !h->icc) color_to_srgb(h, all);
                j->from = all;
                result = raw_room(j->out, h->w, h->h) ? 0 : -1;
                if (!result) jobs_for((h->h + ROWS - 1) / ROWS, bytes, j);
            } else {
                Kept *k = &j->kept[f.save];
                kept_free(k, n);
                *k = (Kept){ all, shown ? h->w : f.w, shown ? h->h : f.h, f.before };
                all = NULL;
            }
        }
        for (int c = 0; all && c < n; c++) plane_free(&all[c]);
        mem_free(all);
    }
    if (result >= 0) *b = (Bits){ .p = f.data + f.size, .end = b->end };
    frame_free(&f);
    return result;
}

bool decode_jxl(const u8 *p, size_t n, Raw *out)
{
    StrBuf own = { 0 };
    if (unbox(&p, &n, &own)) { p = (const u8 *)own.s; n = own.n; }
    Jxl *j = mem_alloc(sizeof *j);
    Bits b = { .p = p, .end = p + n };
    j->out = out;
    bool ok = n > 2 && head_read(&b, &j->h) && j->h.w <= 32768 && j->h.h <= 32768 && FITS(j->h.w, j->h.h) && (!j->h.icc || head_icc(&b, &out->icc));
    if (ok) {
        bits_get(&b, b.n & 7);
        if (j->h.xyb) out->icc.n = 0;                   /* that is only how they were; what comes out is sRGB */
        for (int i = 0; i < j->h.extras; i++) if (j->h.extra[i].kind == EXTRA_ALPHA) { out->alpha = true; out->premultiplied = j->h.extra[i].premultiplied; break; }
        if (j->h.grey) out->kind = RAW_GREY;
        out->turn = j->h.turn;
        if (j->h.preview) {                             /* a small one before: it is jumped over */
            Frame f;
            ok = frame_open(&f, &j->h, &b, j->h.pw, j->h.ph);
            if (ok) b = (Bits){ .p = f.data + f.size, .end = b.end };
            frame_free(&f);
        }
        int more = ok ? 1 : -1;
        while (more == 1) more = frame(j, &b);
        ok = !more;
    }
    for (int i = 0; i < 4; i++) kept_free(&j->kept[i], 3 + j->h.extras);
    for (int i = 0; i < 5; i++) for (int c = 0; c < 3; c++) plane_free(&j->lf[i][c]);
    head_free(&j->h);
    mem_free(j);
    sb_free(&own);
    return ok;
}
