/* JPEG (ITU T.81): sequential and progressive, with codes of Huffman.

   First all the coefficients, then the pixels. The parts between restart marks do
   not depend on each other, so they are read at the same time; the pixels always
   are made by rows, at the same time. */
#include "files/decoder.h"
#include "jobs/jobs.h"

static const u8 zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

typedef struct { u16 fast[512]; i32 most[18], delta[17]; u8 vals[256]; bool ok; } Codes;     /* fast: length and value of the short ones */
typedef struct { int id, h, v, q, bw, bh, stride, rows; i16 *c; u8 *px; } Part;              /* sizes in blocks */
typedef struct {
    int w, h, n, hmax, vmax, mw, mh, every;             /* mw, mh: in units; every: units between marks */
    bool progressive, framed;
    Part part[4];
    Codes dc[4], ac[4];
    u16 q[4][64];
    int adobe;                                          /* -1: it does not say */
    Raw *out;
    bool as_is;
} Jpeg;

/* ---- codes ---- */

static void codes(Codes *t, const u8 *bits, const u8 *vals, int n)
{
    memset(t, 0, sizeof *t);
    memcpy(t->vals, vals, (size_t)n);
    i32 code = 0, k = 0;
    for (int l = 1; l <= 16; l++) {
        t->delta[l] = k - code;
        for (int i = 0; i < bits[l - 1]; i++, code++, k++)
            if (l <= 9) for (int j = 0; j < 1 << (9 - l); j++) { int at = (code << (9 - l)) + j; if (at < 512) t->fast[at] = (u16)(l << 8 | vals[k]); }
        t->most[l] = bits[l - 1] ? code : -1;
        code <<= 1;
    }
    t->ok = true;
}

typedef struct { const u8 *p, *end; u32 acc; int have; int over; int pred[4], blank; } In;

static void fill(In *s)
{
    while (s->have <= 24) {
        u32 b = 0;
        if (s->p < s->end) {
            b = *s->p++;
            if (b == 0xFF) { if (s->p < s->end && *s->p == 0) s->p++; else { s->p = s->end; b = 0; s->over++; } }
        } else s->over++;
        s->acc |= b << (24 - s->have);
        s->have += 8;
    }
}

static int bits(In *s, int n)
{
    if (!n) return 0;
    if (s->have < n) fill(s);
    int v = (int)(s->acc >> (32 - n));
    s->acc <<= n;
    s->have -= n;
    return v;
}

static int code(In *s, const Codes *t)
{
    if (s->have < 16) fill(s);
    u32 f = t->fast[s->acc >> 23];
    if (f) { s->acc <<= f >> 8; s->have -= (int)(f >> 8); return (int)(f & 255); }
    for (int l = 10; l <= 16; l++) {
        i32 c = (i32)(s->acc >> (32 - l));
        if (t->most[l] >= 0 && c < t->most[l]) { s->acc <<= l; s->have -= l; return t->vals[(c + t->delta[l]) & 255]; }
    }
    s->over += 1000;
    return 0;
}

static int extend(int v, int n) { return n && v < 1 << (n - 1) ? v - (1 << n) + 1 : v; }

/* ---- one block ---- */

typedef struct { Jpeg *j; int n, part[4], dc[4], ac[4], from, to, high, low; const u8 **at; int marks, units, across; } Scan;

static void whole(In *s, const Scan *k, int i, i16 *b)
{
    int n = code(s, &k->j->dc[k->dc[i]]) & 15;
    s->pred[i] += extend(bits(s, n), n);
    b[0] = (i16)s->pred[i];
    for (int z = 1; z < 64; z++) {
        int c = code(s, &k->j->ac[k->ac[i]]), run = c >> 4, size = c & 15;
        if (!size) { if (run < 15) break; z += 15; continue; }
        z += run;
        if (z > 63) break;
        b[zigzag[z]] = (i16)extend(bits(s, size), size);
    }
}

static void first_ac(In *s, const Scan *k, i16 *b)
{
    if (s->blank) { s->blank--; return; }
    for (int z = k->from; z <= k->to; z++) {
        int c = code(s, &k->j->ac[k->ac[0]]), run = c >> 4, size = c & 15;
        if (!size) {
            if (run < 15) { s->blank = (1 << run) - 1 + bits(s, run); return; }
            z += 15;
            continue;
        }
        z += run;
        if (z > 63) return;
        b[zigzag[z]] = (i16)(extend(bits(s, size), size) * (1 << k->low));
    }
}

/* One bit more of each that is not zero, and the new ones between them. */
static void more_ac(In *s, const Scan *k, i16 *b)
{
    int plus = 1 << k->low, z = k->from;
#define REFINE(c) do { if (bits(s, 1) && !((c) & plus)) (c) = (i16)((c) + ((c) > 0 ? plus : -plus)); } while (0)
    if (!s->blank)
        for (; z <= k->to; z++) {
            int c = code(s, &k->j->ac[k->ac[0]]), run = c >> 4, v = 0;
            if (c & 15) v = bits(s, 1) ? plus : -plus;
            else if (run < 15) { s->blank = (1 << run) + bits(s, run); break; }
            for (; z <= k->to; z++) {
                i16 *q = &b[zigzag[z]];
                if (*q) { REFINE(*q); continue; }
                if (!run--) { if (v) *q = (i16)v; break; }
            }
            if (s->over > 6) return;
        }
    if (s->blank) {
        for (; z <= k->to; z++) { i16 *q = &b[zigzag[z]]; if (*q) REFINE(*q); }
        s->blank--;
    }
}

static void block(In *s, const Scan *k, int i, i16 *b)
{
    if (!k->j->progressive) { whole(s, k, i, b); return; }
    if (k->from) { if (k->high) more_ac(s, k, b); else first_ac(s, k, b); return; }
    if (k->high) { if (bits(s, 1)) b[0] = (i16)(b[0] | 1 << k->low); return; }
    int n = code(s, &k->j->dc[k->dc[i]]) & 15;
    s->pred[i] += extend(bits(s, n), n);
    b[0] = (i16)(s->pred[i] * (1 << k->low));
}

static void stretch(int m, void *ctx)
{
    const Scan *k = ctx;
    const Jpeg *j = k->j;
    In s = { .p = k->at[m], .end = k->at[m + 1] };
    int each = j->every ? j->every : k->units;
    for (int u = m * each; u < imin(k->units, (m + 1) * each); u++) {
        int ux = u % k->across, uy = u / k->across;
        if (k->n == 1) {
            const Part *p = &j->part[k->part[0]];
            block(&s, k, 0, p->c + ((size_t)uy * (size_t)p->stride + (size_t)ux) * 64);
        } else
            for (int i = 0; i < k->n; i++) {
                const Part *p = &j->part[k->part[i]];
                for (int y = 0; y < p->v; y++)
                    for (int x = 0; x < p->h; x++) block(&s, k, i, p->c + ((size_t)(uy * p->v + y) * (size_t)p->stride + (size_t)(ux * p->h + x)) * 64);
            }
        if (s.over > 6) return;            /* cut short: the rest stays as it was */
    }
}

/* ---- pixels ---- */

static void idct(const i16 *c, const u16 *q, u8 *out, int stride)
{
    static const float k[8] = { 1, 1.387039845f, 1.306562965f, 1.175875602f, 1, .785694958f, .541196100f, .275899379f };
    float t[64];
    bool flat = true;
    for (int i = 1; i < 64 && flat; i++) flat = !c[i];
    if (flat) {
        u8 v = (u8)iclamp((int)floorf((float)(c[0] * q[0]) / 8 + 128.5f), 0, 255);
        for (int y = 0; y < 8; y++) memset(out + y * stride, v, 8);
        return;
    }
    for (int i = 0; i < 64; i++) t[i] = (float)(c[i] * q[i]) * k[i >> 3] * k[i & 7] / 8;
#define PASS(p, s) do { \
        float a0 = p[0] + p[4 * s], a1 = p[0] - p[4 * s], a3 = p[2 * s] + p[6 * s], a2 = (p[2 * s] - p[6 * s]) * 1.414213562f - a3; \
        float b0 = a0 + a3, b3 = a0 - a3, b1 = a1 + a2, b2 = a1 - a2; \
        float z3 = p[5 * s] + p[3 * s], z0 = p[5 * s] - p[3 * s], z1 = p[s] + p[7 * s], z2 = p[s] - p[7 * s]; \
        float o7 = z1 + z3, o5 = (z1 - z3) * 1.414213562f, z5 = (z0 + z2) * 1.847759065f; \
        float o4 = z5 - z2 * 1.082392200f, o6 = z5 - z0 * 2.613125930f; \
        o6 -= o7; o5 -= o6; o4 -= o5; \
        p[0] = b0 + o7; p[7 * s] = b0 - o7; p[s] = b1 + o6; p[6 * s] = b1 - o6; \
        p[2 * s] = b2 + o5; p[5 * s] = b2 - o5; p[3 * s] = b3 + o4; p[4 * s] = b3 - o4; } while (0)
    for (int i = 0; i < 8; i++) { float *p = t + i; PASS(p, 8); }
    for (int i = 0; i < 8; i++) { float *p = t + i * 8; PASS(p, 1); }
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) out[y * stride + x] = (u8)fclamp(t[y * 8 + x] + 128.5f, 0, 255);
}

static void samples(int row, void *ctx)
{
    const Jpeg *j = ctx;
    for (int i = 0; i < j->n; i++) {
        const Part *p = &j->part[i];
        for (int y = row * p->v; y < (row + 1) * p->v; y++)
            for (int x = 0; x < p->stride; x++)
                idct(p->c + ((size_t)y * (size_t)p->stride + (size_t)x) * 64, j->q[p->q], p->px + (size_t)y * 64 * (size_t)p->stride + (size_t)x * 8, p->stride * 8);
    }
}

/* A row of one part at the size of the picture, between its neighbours when it has fewer. */
static void spread(const Jpeg *j, const Part *p, int y, u8 *out)
{
    int cw = (j->w * p->h + j->hmax - 1) / j->hmax, ch = (j->h * p->v + j->vmax - 1) / j->vmax, stride = p->stride * 8;
    int fy = ((2 * y + 1) * p->v * 128) / j->vmax - 128, y0 = fy >> 8, ky = fy & 255;
    const u8 *a = p->px + (size_t)iclamp(y0, 0, ch - 1) * (size_t)stride, *b = p->px + (size_t)iclamp(y0 + 1, 0, ch - 1) * (size_t)stride;
    if (p->h == j->hmax) {
        if (!ky) memcpy(out, a, (size_t)j->w);
        else for (int x = 0; x < j->w; x++) out[x] = (u8)((a[x] * (256 - ky) + b[x] * ky + 128) >> 8);
        return;
    }
    for (int x = 0; x < j->w; x++) {
        int fx = ((2 * x + 1) * p->h * 128) / j->hmax - 128, x0 = fx >> 8, kx = fx & 255, l = iclamp(x0, 0, cw - 1), r = iclamp(x0 + 1, 0, cw - 1);
        out[x] = (u8)(((a[l] * (256 - kx) + a[r] * kx) * (256 - ky) + (b[l] * (256 - kx) + b[r] * kx) * ky + 32768) >> 16);
    }
}

#define ROWS 32
static void colors(int i, void *ctx)
{
    const Jpeg *j = ctx;
    u8 *line = mem_alloc((size_t)j->w * 4), *c[4];
    for (int k = 0; k < 4; k++) c[k] = line + (size_t)j->w * (size_t)k;
    bool ycc = !j->as_is && (j->n == 3 ? j->adobe != 0 && !(j->adobe < 0 && j->part[0].id == 'R' && j->part[1].id == 'G') : j->n == 4 && j->adobe == 2);
    for (int y = i * ROWS; y < imin(j->h, (i + 1) * ROWS); y++) {
        u32 *o = j->out->px + (size_t)y * (size_t)j->w;
        for (int k = 0; k < j->n; k++) spread(j, &j->part[k], y, c[k]);
        for (int x = 0; x < j->w; x++) {
            int r = c[0][x], g = r, b = r;
            if (j->n >= 3) { g = c[1][x]; b = c[2][x]; }
            if (ycc) {
                int l = (r << 16) + 32768, cb = g - 128, cr = b - 128;
                r = iclamp((l + 91881 * cr) >> 16, 0, 255);
                g = iclamp((l - 22554 * cb - 46802 * cr) >> 16, 0, 255);
                b = iclamp((l + 116130 * cb) >> 16, 0, 255);
            }
            if (j->n < 4) { o[x] = argb(255, (u32)r, (u32)g, (u32)b); continue; }
            u32 v = (u32)c[3][x] << 24 | (u32)b << 16 | (u32)g << 8 | (u32)r;
            o[x] = j->adobe >= 0 && !j->as_is ? ~v : v;         /* those of Adobe say how much paper is left */
        }
    }
    mem_free(line);
}

/* ---- the file ---- */

static bool frame(Jpeg *j, const u8 *d, size_t n)
{
    if (j->framed || n < 6 || d[0] != 8) return false;
    j->h = (int)get16b(d + 1);
    j->w = (int)get16b(d + 3);
    j->n = d[5];
    if ((j->n != 1 && j->n != 3 && j->n != 4) || n < 6 + 3 * (size_t)j->n || !raw_room(j->out, j->w, j->h)) return false;
    j->hmax = j->vmax = 1;
    for (int i = 0; i < j->n; i++) {
        Part *p = &j->part[i];
        const u8 *c = d + 6 + i * 3;
        *p = (Part){ .id = c[0], .h = c[1] >> 4, .v = c[1] & 15, .q = c[2] & 3 };
        if (p->h < 1 || p->h > 4 || p->v < 1 || p->v > 4) return false;
        j->hmax = imax(j->hmax, p->h);
        j->vmax = imax(j->vmax, p->v);
    }
    j->mw = (j->w + 8 * j->hmax - 1) / (8 * j->hmax);
    j->mh = (j->h + 8 * j->vmax - 1) / (8 * j->vmax);
    j->framed = true;
    for (int i = 0; i < j->n; i++) {
        Part *p = &j->part[i];
        p->bw = ((j->w * p->h + j->hmax - 1) / j->hmax + 7) / 8;
        p->bh = ((j->h * p->v + j->vmax - 1) / j->vmax + 7) / 8;
        p->stride = j->mw * p->h;
        p->rows = j->mh * p->v;
        p->c = calloc((size_t)p->stride * (size_t)p->rows, 64 * sizeof(i16));
        if (!p->c) return false;
    }
    return true;
}

/* Reads one scan; returns where the next mark is. */
static const u8 *scan(Jpeg *j, const u8 *d, size_t n, const u8 *p, const u8 *end, bool *ok)
{
    Scan k = { .j = j, .n = n ? d[0] : 0 };
    *ok = false;
    if (!j->framed || k.n < 1 || k.n > j->n || n < 4 + 2 * (size_t)k.n) return end;
    for (int i = 0; i < k.n; i++) {
        int at = 0;
        while (at < j->n && j->part[at].id != d[1 + i * 2]) at++;
        if (at == j->n) return end;
        k.part[i] = at;
        k.dc[i] = d[2 + i * 2] >> 4 & 3;
        k.ac[i] = d[2 + i * 2] & 3;
    }
    const u8 *s = d + 1 + k.n * 2;
    k.from = s[0];
    k.to = s[1];
    k.high = s[2] >> 4;
    k.low = s[2] & 15;
    if (k.from > 63 || k.to > 63 || k.low > 13 || (j->progressive && k.from && k.n > 1)) return end;
    const Part *one = &j->part[k.part[0]];
    k.across = k.n == 1 ? one->bw : j->mw;
    k.units = k.across * (k.n == 1 ? one->bh : j->mh);
    VEC(const u8 *) at = { 0 };
    vec_push(&at, p);
    while (p + 1 < end) {
        const u8 *f = memchr(p, 0xFF, (size_t)(end - 1 - p));
        if (!f) { p = end; break; }
        if (f[1] >= 0xD0 && f[1] <= 0xD7) vec_push(&at, f + 2);
        else if (f[1] != 0 && f[1] != 0xFF) { p = f; break; }
        p = f + (f[1] == 0xFF ? 1 : 2);
    }
    if (p + 1 >= end) p = end;
    vec_push(&at, p);
    k.marks = j->every ? imin(at.n - 1, (k.units + j->every - 1) / j->every) : 1;
    if (!j->every) at.v[1] = p;
    k.at = at.v;
    jobs_for(k.marks, stretch, &k);
    vec_free(&at);
    *ok = true;
    return p;
}

static void profile(StrBuf *icc, const u8 *p, const u8 *end)
{
    /* it comes in pieces, each with its number */
    for (int want = 1; want < 256; want++) {
        bool found = false;
        for (const u8 *q = p + 2; q + 4 <= end && q[0] == 0xFF && q[1] != 0xDA;) {
            size_t n = get16b(q + 2);
            if (n < 2 || n > (size_t)(end - q - 2)) break;
            if (q[1] == 0xE2 && n >= 16 && !memcmp(q + 4, "ICC_PROFILE", 12) && q[16] == want) { sb_add(icc, (const char *)q + 18, n - 16); found = true; }
            q += n + 2;
        }
        if (!found) return;
    }
}

static bool marks(Jpeg *j, const u8 *p, const u8 *end, bool *any)
{
    if (end - p < 4 || p[0] != 0xFF || p[1] != 0xD8) return false;
    for (p += 2; p + 4 <= end;) {
        if (p[0] != 0xFF) { p++; continue; }
        int m = p[1];
        if (m == 0xFF || m == 0 || (m >= 0xD0 && m <= 0xD8) || m == 1) { p += m == 0xFF ? 1 : 2; continue; }
        if (m == 0xD9) break;
        size_t n = get16b(p + 2);
        if (n < 2 || n > (size_t)(end - p - 2)) break;
        const u8 *d = p + 4;
        n -= 2;
        p = d + n;
        if (m == 0xDB)
            while (n >= 65) {
                int wide = d[0] >> 4, t = d[0] & 3;
                if (n < (wide ? 129u : 65u)) break;
                for (int i = 0; i < 64; i++) j->q[t][zigzag[i]] = (u16)(wide ? get16b(d + 1 + i * 2) : d[1 + i]);
                n -= wide ? 129 : 65;
                d += wide ? 129 : 65;
            }
        else if (m == 0xC4)
            while (n >= 17) {
                int sum = 0;
                for (int i = 0; i < 16; i++) sum += d[1 + i];
                if (sum > 256 || n < 17 + (size_t)sum) break;
                codes(d[0] >> 4 ? &j->ac[d[0] & 3] : &j->dc[d[0] & 3], d + 1, d + 17, sum);
                n -= 17 + (size_t)sum;
                d += 17 + sum;
            }
        else if (m == 0xDD && n >= 2) j->every = (int)get16b(d);
        else if (m == 0xC0 || m == 0xC1 || m == 0xC2) { j->progressive = m == 0xC2; if (!frame(j, d, n)) return false; }
        else if (m >= 0xC3 && m <= 0xCF) return false;          /* without loss, or arithmetic codes */
        else if (m == 0xEE && n >= 12 && !memcmp(d, "Adobe", 5)) j->adobe = d[11];
        else if (m == 0xE0 && n >= 12 && !memcmp(d, "JFIF", 5) && d[7]) j->out->dpi = get16b(d + 8) * (d[7] == 2 ? 2.54 : 1);
        else if (m == 0xE1 && n > 14 && !memcmp(d, "Exif\0", 6)) j->out->turn = exif_turn(d + 6, n - 6);
        else if (m == 0xDA) { bool ok; p = scan(j, d, n, p, end, &ok); *any |= ok; }
    }
    return true;
}

bool decode_jpeg_part(const u8 *tables, size_t tn, const u8 *p, size_t n, Raw *out, bool as_is)
{
    Jpeg *j = mem_alloc(sizeof *j);
    bool any = false;
    j->adobe = -1;
    j->out = out;
    j->as_is = as_is;
    if (tn) marks(j, tables, tables + tn, &any);
    bool ok = marks(j, p, p + n, &any) && any;
    if (ok) {
        for (int i = 0; i < j->n; i++) { Part *q = &j->part[i]; ok &= (q->px = malloc((size_t)q->stride * (size_t)q->rows * 64)) != NULL; }
        if (ok) {
            jobs_for(j->mh, samples, j);
            for (int i = 0; i < j->n; i++) { free(j->part[i].c); j->part[i].c = NULL; }
            jobs_for((j->h + ROWS - 1) / ROWS, colors, j);
        }
        out->kind = j->n == 1 ? RAW_GREY : j->n == 4 ? RAW_CMYK : RAW_COLOR;
        if (!tn) profile(&out->icc, p, p + n);
    }
    for (int i = 0; i < 4; i++) { free(j->part[i].c); free(j->part[i].px); }
    mem_free(j);
    return ok;
}

bool decode_jpeg(const u8 *p, size_t n, Raw *out) { return decode_jpeg_part(NULL, 0, p, n, out, false); }
