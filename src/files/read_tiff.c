/* TIFF 6 and BigTIFF: strips and tiles, 1 to 32 bits, plain, PackBits, LZW, Deflate
   or JPEG. Of several pages, the first. */
#include "color/space.h"
#include "core/deflate.h"
#include "files/decoder.h"
#include "jobs/jobs.h"
#include "platform/win.h"

typedef struct { const u8 *p; size_t n; bool big, huge; } File;
typedef struct { int type; u64 count; size_t at; } Tag;         /* at: where its values are */

static u64 number(const File *f, size_t at, int size)
{
    u64 v = 0;
    if (at > f->n || (size_t)size > f->n - at) return 0;
    for (int i = 0; i < size; i++) v |= (u64)f->p[at + (size_t)i] << 8 * (f->big ? size - 1 - i : i);
    return v;
}

static int type_size(int t) { static const u8 s[19] = { 0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8, 4, 0, 0, 8, 8, 8 }; return t >= 0 && t < 19 ? s[t] : 0; }

static bool open_(File *f, const u8 *p, size_t n, size_t *dir)
{
    *f = (File){ p, n, false, false };
    if (n < 16 || (memcmp(p, "II", 2) && memcmp(p, "MM", 2))) return false;
    f->big = p[0] == 'M';
    int v = (int)number(f, 2, 2);
    f->huge = v == 43;
    if (v != 42 && v != 43) return false;
    *dir = (size_t)(f->huge ? number(f, 8, 8) : number(f, 4, 4));
    return *dir < n;
}

static bool find(const File *f, size_t dir, int want, Tag *t)
{
    int entry = f->huge ? 20 : 12, wide = f->huge ? 8 : 4;
    u64 n = number(f, dir, f->huge ? 8 : 2);
    size_t at = dir + (f->huge ? 8 : 2);
    for (u64 i = 0; i < n && i < 4096 && at + (size_t)entry <= f->n; i++, at += (size_t)entry) {
        if ((int)number(f, at, 2) != want) continue;
        t->type = (int)number(f, at + 2, 2);
        t->count = number(f, at + 4, wide);
        int size = type_size(t->type);
        t->at = at + 4 + (size_t)wide;
        if (!size || t->count > f->n) return false;
        if (t->count * (u64)size > (u64)wide) t->at = (size_t)number(f, t->at, wide);
        return t->at <= f->n && t->count * (u64)size <= f->n - t->at;
    }
    return false;
}

static u64 item(const File *f, const Tag *t, u64 i) { int s = type_size(t->type); return i < t->count ? number(f, t->at + (size_t)i * (size_t)s, s) : 0; }
static u64 first(const File *f, size_t dir, int tag, u64 def) { Tag t; return find(f, dir, tag, &t) && t.count ? item(f, &t, 0) : def; }

int exif_turn(const u8 *p, size_t n)
{
    File f;
    size_t dir;
    return open_(&f, p, n, &dir) ? (int)first(&f, dir, 274, 0) : 0;
}

typedef struct {
    File f;
    Raw *out;
    int bits, spp, photo, pack, predict, cw, ch, across, down, planes, format, invert_bits;
    int alpha;                  /* which sample, or -1 */
    Tag at, size, jpeg;
    bool has_jpeg;
    u32 *palette;
    volatile LONG bad;
} Tiff;

static size_t packbits(const u8 *p, size_t n, u8 *out, size_t cap)
{
    size_t i = 0, o = 0;
    while (i < n && o < cap) {
        int c = (signed char)p[i++];
        if (c == -128) continue;
        size_t k = (size_t)(c < 0 ? 1 - c : c + 1);
        if (k > cap - o) k = cap - o;
        if (c < 0) { if (i >= n) break; memset(out + o, p[i++], k); }
        else { if (k > n - i) k = n - i; memcpy(out + o, p + i, k); i += k; }
        o += k;
    }
    return o;
}

static void unpredict(const Tiff *t, u8 *b, int spp, size_t stride)
{
    int bytes = t->bits / 8;
    if (t->predict == 2 && bytes >= 1)
        for (int y = 0; y < t->ch; y++) {
            File r = { b + (size_t)y * stride, stride, t->f.big, false };
            u8 *q = b + (size_t)y * stride;
            for (int i = spp; i < t->cw * spp; i++) {
                if (bytes == 1) { q[i] = (u8)(q[i] + q[i - spp]); continue; }
                u64 v = number(&r, (size_t)(i * bytes), bytes) + number(&r, (size_t)((i - spp) * bytes), bytes);
                for (int k = 0; k < bytes; k++) q[i * bytes + k] = (u8)(v >> 8 * (t->f.big ? bytes - 1 - k : k));
            }
        }
    if (t->predict == 3 && bytes > 1) {                 /* the bytes of each kind together, the highest first */
        u8 *line = mem_alloc(stride);
        for (int y = 0; y < t->ch; y++) {
            u8 *q = b + (size_t)y * stride;
            int n = t->cw * spp;
            for (int i = spp; i < n * bytes; i++) q[i] = (u8)(q[i] + q[i - spp]);
            for (int i = 0; i < n; i++) for (int k = 0; k < bytes; k++) line[i * bytes + (t->f.big ? k : bytes - 1 - k)] = q[k * n + i];
            memcpy(q, line, stride);
        }
        mem_free(line);
    }
}

/* From 0 to 65535. */
static u32 sample(const Tiff *t, const u8 *r, int i)
{
    if (t->bits < 8) {
        int bit = i * t->bits, most = (1 << t->bits) - 1;
        return (u32)(r[bit >> 3] >> (8 - t->bits - (bit & 7)) & most) * 65535u / (u32)most;
    }
    if (t->bits == 8) return r[i] * 257u;
    const u8 *p = r + i * (t->bits / 8);
    if (t->bits == 16) return t->f.big ? get16b(p) : get16l(p);
    u32 v = t->f.big ? get32b(p) : get32l(p);
    if (t->format != 3) return v >> 16;
    float x;
    memcpy(&x, &v, 4);
    return linear_to_srgb(x > 0 ? x : 0) * 257u;        /* these are of light */
}

static u32 lab(u32 l, u32 a, u32 b)
{
    double v[3] = { l * 100. / 255, (signed char)a, (signed char)b }, xyz[3], rgb[3];
    lab_to_xyz(v, xyz);
    xyz_to_linear_srgb(xyz, rgb);
    return argb(255, linear_to_srgb((float)rgb[0]), linear_to_srgb((float)rgb[1]), linear_to_srgb((float)rgb[2]));
}

static u32 color(const Tiff *t, const u32 *v)
{
#define V(i) to8(v[i])
    u32 a = t->alpha >= 0 ? V(t->alpha) : 255, l = V(0);
    switch (t->photo) {
    case 0: l = 255 - l; return argb(a, l, l, l);
    case 1: return argb(a, l, l, l);
    case 5: return V(3) << 24 | V(2) << 16 | V(1) << 8 | l;
    case 6: {
        int y = (int)l, cb = (int)V(1) - 128, cr = (int)V(2) - 128;
        return argb(a, (u32)iclamp(y + (int)floorf(1.402f * (float)cr + .5f), 0, 255), (u32)iclamp(y - (int)floorf(.344136f * (float)cb + .714136f * (float)cr + .5f), 0, 255), (u32)iclamp(y + (int)floorf(1.772f * (float)cb + .5f), 0, 255));
    }
    case 8: return lab(l, V(1), V(2));
    }
    return argb(a, l, V(1), V(2));
}

static void piece(int i, void *ctx)
{
    Tiff *t = ctx;
    Raw *o = t->out;
    int x0 = i % t->across * t->cw, y0 = i / t->across * t->ch, w = imin(t->cw, o->w - x0), h = imin(t->ch, o->h - y0);
    int spp = t->planes > 1 ? 1 : t->spp;
    size_t stride = ((size_t)t->cw * (size_t)spp * (size_t)t->bits + 7) / 8, need = stride * (size_t)t->ch;
    u8 *buf = NULL;
    if (t->pack != 7 && !(buf = calloc(need, (size_t)t->planes))) { InterlockedIncrement(&t->bad); return; }
    size_t got = 0;
    for (int s = 0; s < t->planes; s++) {
        u64 k = (u64)s * (u64)t->across * (u64)t->down + (u64)i;
        size_t from = (size_t)item(&t->f, &t->at, k), size = (size_t)item(&t->f, &t->size, k);
        if (from >= t->f.n) continue;
        if (size > t->f.n - from || !size) size = t->f.n - from;
        const u8 *p = t->f.p + from;
        if (t->pack == 7) {
            Raw r = { 0 };
            bool ok = decode_jpeg_part(t->has_jpeg ? t->f.p + t->jpeg.at : NULL, t->has_jpeg ? (size_t)t->jpeg.count : 0, p, size, &r, t->photo != 6);
            for (int y = 0; ok && y < imin(h, r.h); y++) {
                u32 *q = o->px + (size_t)(y0 + y) * (size_t)o->w + x0;
                memcpy(q, r.px + (size_t)y * (size_t)r.w, (size_t)imin(w, r.w) * 4);
                if (t->photo == 0) for (int x = 0; x < imin(w, r.w); x++) q[x] ^= 0xFFFFFF;
            }
            if (!ok) InterlockedIncrement(&t->bad);
            free(r.px);
            sb_free(&r.icc);
            return;
        }
        u8 *to = buf + need * (size_t)s, *turned = NULL;
        if (t->invert_bits) {
            turned = mem_alloc(size);
            for (size_t b = 0; b < size; b++) { u32 v = p[b], r = 0; for (int q = 0; q < 8; q++) r |= (v >> q & 1) << (7 - q); turned[b] = (u8)r; }
            p = turned;
        }
        size_t had = 0;
        switch (t->pack) {
        case 1: had = size < need ? size : need; memcpy(to, p, had); break;
        case 5: had = lzw_read(p, size, 8, true, to, need); break;
        case 32773: had = packbits(p, size, to, need); break;
        case 8: case 32946: if (size > 2) had = inflate_some(to, need, p + 2, size - 2); break;
        }
        mem_free(turned);
        got += had;
        if (had) unpredict(t, to, spp, stride);
    }
    if (!got) InterlockedIncrement(&t->bad);
    for (int y = 0; y < h && got; y++) {
        const u8 *r = buf + (size_t)y * stride;
        u32 *q = o->px + (size_t)(y0 + y) * (size_t)o->w + x0;
        if (t->bits == 8 && t->photo == 2 && t->planes == 1) {
            for (int x = 0; x < w; x++, r += spp) q[x] = argb(t->alpha >= 0 ? r[t->alpha] : 255, r[0], r[1], r[2]);
            continue;
        }
        for (int x = 0; x < w; x++) {
            u32 v[8] = { 0 };
            if (t->palette) {
                int bit = x * t->bits;
                q[x] = t->palette[t->bits == 8 ? r[x] : r[bit >> 3] >> (8 - t->bits - (bit & 7)) & ((1 << t->bits) - 1)];
                continue;
            }
            for (int s = 0; s < imin(t->spp, 8); s++) v[s] = t->planes > 1 ? sample(t, r + need * (size_t)s, x) : sample(t, r, x * spp + s);
            q[x] = color(t, v);
        }
    }
    free(buf);
}

bool decode_tiff(const u8 *p, size_t n, Raw *out)
{
    Tiff t = { .out = out, .alpha = -1 };
    size_t dir;
    Tag g;
    if (!open_(&t.f, p, n, &dir)) return false;
    const File *f = &t.f;
#define TAG(k, def) ((int)first(f, dir, k, def))
    double w = (double)first(f, dir, 256, 0), h = (double)first(f, dir, 257, 0);
    t.bits = TAG(258, 1);
    t.pack = TAG(259, 1);
    t.photo = TAG(262, 1);
    t.spp = TAG(277, 1);
    t.predict = TAG(317, 1);
    t.format = TAG(339, 1);
    t.invert_bits = TAG(266, 1) == 2 && t.pack != 7;
    int colors = t.photo == 2 || t.photo == 6 || t.photo == 8 ? 3 : t.photo == 5 ? 4 : 1;
    if (!(t.bits == 1 || t.bits == 2 || t.bits == 4 || t.bits == 8 || t.bits == 16 || t.bits == 32) || t.spp < colors || t.spp > 64) return false;
    if (t.photo < 0 || t.photo == 4 || t.photo == 7 || t.photo > 8 || (t.photo == 3 && t.bits > 8)) return false;
    if (t.pack != 1 && t.pack != 5 && t.pack != 7 && t.pack != 8 && t.pack != 32946 && t.pack != 32773) return false;
    if (t.photo == 6 && t.pack != 7 && (!find(f, dir, 530, &g) || item(f, &g, 0) != 1 || item(f, &g, 1) != 1)) return false;
    if (find(f, dir, 338, &g) && t.spp > colors && t.photo != 5) {
        int kind = (int)item(f, &g, 0);
        if (kind == 1 || kind == 2) { t.alpha = colors; out->alpha = true; out->premultiplied = kind == 1; }
    }
    if (t.alpha >= 8) return false;
    t.planes = TAG(284, 1) == 2 ? imin(t.spp, 8) : 1;
    if (!raw_room(out, w, h)) return false;
    bool tiles = find(f, dir, 324, &t.at) && find(f, dir, 325, &t.size);
    if (tiles) { t.cw = TAG(322, 0); t.ch = TAG(323, 0); }
    else {
        if (!find(f, dir, 273, &t.at)) return false;
        find(f, dir, 279, &t.size);
        t.cw = out->w;
        u64 rows = first(f, dir, 278, (u64)out->h);
        t.ch = rows > (u64)out->h ? out->h : (int)rows;
    }
    if (t.cw < 1 || t.ch < 1 || (double)t.cw * t.ch * t.bits * t.spp > 8e10 || t.cw > out->w + 65536 || t.ch > out->h + 65536) return false;
    t.across = (out->w + t.cw - 1) / t.cw;
    t.down = (out->h + t.ch - 1) / t.ch;
    t.has_jpeg = find(f, dir, 347, &t.jpeg);
    if (t.photo == 3) {
        int all = 1 << t.bits;
        if (!find(f, dir, 320, &g) || g.count < (u64)all * 3) return false;
        t.palette = mem_alloc((size_t)all * 4);
        for (int i = 0; i < all; i++) t.palette[i] = argb(255, to8((u32)item(f, &g, (u64)i)), to8((u32)item(f, &g, (u64)(i + all))), to8((u32)item(f, &g, (u64)(i + 2 * all))));
    }
    if (find(f, dir, 282, &g) && g.type == 5) {
        double a = (double)number(f, g.at, 4), b = (double)number(f, g.at + 4, 4);
        int unit = TAG(296, 2);
        if (b > 0 && unit != 1) out->dpi = a / b * (unit == 3 ? 2.54 : 1);
    }
    if (find(f, dir, 34675, &g)) sb_add(&out->icc, (const char *)p + g.at, (size_t)g.count);
    out->turn = TAG(274, 0);
    out->kind = t.photo == 5 ? RAW_CMYK : colors == 1 && t.photo != 3 ? RAW_GREY : RAW_COLOR;
    if (t.photo == 8) sb_free(&out->icc);
    int all = t.across * t.down;
    jobs_for(all, piece, &t);
    mem_free(t.palette);
    if (t.bad) out->alpha = true;
    return t.bad < all;
}
