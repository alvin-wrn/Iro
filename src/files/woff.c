#include "files/woff.h"
#include "core/brotli.h"
#include "core/deflate.h"
#include "core/str.h"
#include "platform/resource.h"

#define MOST ((size_t)1 << 28)      /* no font is this big */

typedef struct { const u8 *p; size_t n, at; bool over; } In;

static u32 get(In *s, int bytes)
{
    u32 v = 0;
    while (bytes--) {
        if (s->at >= s->n) { s->over = true; return 0; }
        v = v << 8 | s->p[s->at++];
    }
    return v;
}

static In part(const In *s, size_t at, size_t n)
{
    if (at > s->n || n > s->n - at) return (In){ .over = true };
    return (In){ s->p + at, n, 0, false };
}

static void put(StrBuf *b, u32 v, int bytes)
{
    u8 s[4];
    for (int i = 0; i < bytes; i++) s[i] = (u8)(v >> (bytes - 1 - i) * 8);
    sb_add(b, (char *)s, (size_t)bytes);
}

static void set32(StrBuf *b, size_t at, u32 v) { for (int i = 0; i < 4; i++) b->s[at + (size_t)i] = (char)(v >> (24 - i * 8)); }

/* ---- the outlines, which WOFF2 takes apart ---- */

typedef struct { StrBuf glyf, loca; int glyphs; } Outlines;

/* The next numbers of a glyph: how much it moves from the point before. */
static void step(In *s, int flag, int *dx, int *dy)
{
    int f = flag & 127, x, y;
    if (f < 84) {
        int b = (int)get(s, 1);
        if (f < 10) { x = 0; y = ((f & 14) << 7) + b; }
        else if (f < 20) { x = (((f - 10) & 14) << 7) + b; y = 0; }
        else { int k = f - 20; x = 1 + (k & 0x30) + (b >> 4); y = 1 + ((k & 0x0C) << 2) + (b & 15); }
    } else if (f < 120) {
        int k = f - 84;
        x = 1 + ((k / 12) << 8) + (int)get(s, 1);
        y = 1 + (((k % 12) >> 2) << 8) + (int)get(s, 1);
    } else if (f < 124) {
        int a = (int)get(s, 1), b = (int)get(s, 1), c = (int)get(s, 1);
        x = (a << 4) + (b >> 4);
        y = ((b & 15) << 8) + c;
    } else { x = (int)get(s, 2); y = (int)get(s, 2); }
    /* below 20 only one of them moves, and there is one sign */
    if (f < 10) *dx = 0, *dy = f & 1 ? y : -y;
    else if (f < 20) *dx = f & 1 ? x : -x, *dy = 0;
    else *dx = f & 1 ? x : -x, *dy = f & 2 ? y : -y;
}

static int short_(In *s)            /* 255UInt16 */
{
    int c = (int)get(s, 1);
    if (c == 253) return (int)get(s, 2);
    if (c == 255) return (int)get(s, 1) + 253;
    if (c == 254) return (int)get(s, 1) + 506;
    return c;
}

static bool outlines(In t, Outlines *o)
{
    get(&t, 2);
    int options = (int)get(&t, 2), n = (int)get(&t, 2);
    get(&t, 2);                     /* how places were written: here always the long way */
    size_t size[7], at = 36;
    In s[7];                        /* contours, points, flags, places, composites, boxes, instructions */
    for (int i = 0; i < 7; i++) size[i] = get(&t, 4);
    for (int i = 0; i < 7; i++) { s[i] = part(&t, at, size[i]); if (s[i].over) return false; at += size[i]; }
    In overlap = options & 1 ? part(&t, at, (size_t)(n + 7) / 8) : (In){ 0 }, has_box = part(&s[5], 0, (size_t)((n + 31) >> 5) << 2);
    if (has_box.over || overlap.over) return false;
    s[5].at = has_box.n;
    o->glyphs = n;
    VEC(int) xs = { 0 }, ys = { 0 }, ends = { 0 };
    VEC(u8) on = { 0 };
    bool ok = true;
    for (int g = 0; g < n && ok; g++) {
        size_t from = o->glyf.n;
        put(&o->loca, (u32)from, 4);
        int nc = (i16)(u16)get(&s[0], 2);
        bool box = has_box.p[g >> 3] & 0x80 >> (g & 7);
        if (!nc) continue;
        put(&o->glyf, (u32)(u16)nc, 2);
        if (nc < 0) {
            bool more = true, code = false;
            for (int i = 0; i < 4; i++) put(&o->glyf, get(&s[5], 2), 2);
            while (more && !s[4].over) {
                u32 flags = get(&s[4], 2);
                int rest = 2 + (flags & 1 ? 4 : 2) + (flags & 8 ? 2 : flags & 0x40 ? 4 : flags & 0x80 ? 8 : 0);
                put(&o->glyf, flags, 2);
                for (int i = 0; i < rest; i++) put(&o->glyf, get(&s[4], 1), 1);
                more = flags & 0x20;
                code |= (flags & 0x100) != 0;
            }
            if (code) { int k = short_(&s[3]); put(&o->glyf, (u32)k, 2); for (int i = 0; i < k && !s[6].over; i++) put(&o->glyf, get(&s[6], 1), 1); }
        } else {
            int x = 0, y = 0, lo[2] = { 1 << 20, 1 << 20 }, hi[2] = { -(1 << 20), -(1 << 20) };
            xs.n = ys.n = ends.n = on.n = 0;
            for (int c = 0; c < nc && !s[1].over; c++) {
                int k = short_(&s[1]);
                for (int i = 0; i < k && !s[2].over; i++) {
                    int f = (int)get(&s[2], 1), dx, dy;
                    step(&s[3], f, &dx, &dy);
                    vec_push(&xs, dx);
                    vec_push(&ys, dy);
                    vec_push(&on, (u8)!(f & 128));
                    x += dx;
                    y += dy;
                    lo[0] = imin(lo[0], x); lo[1] = imin(lo[1], y); hi[0] = imax(hi[0], x); hi[1] = imax(hi[1], y);
                }
                vec_push(&ends, xs.n - 1);
            }
            if (!xs.n) lo[0] = lo[1] = hi[0] = hi[1] = 0;
            if (box) for (int i = 0; i < 4; i++) put(&o->glyf, get(&s[5], 2), 2);
            else { put(&o->glyf, (u32)lo[0] & 0xFFFF, 2); put(&o->glyf, (u32)lo[1] & 0xFFFF, 2); put(&o->glyf, (u32)hi[0] & 0xFFFF, 2); put(&o->glyf, (u32)hi[1] & 0xFFFF, 2); }
            for (int i = 0; i < ends.n; i++) put(&o->glyf, (u32)ends.v[i], 2);
            int k = short_(&s[3]);
            put(&o->glyf, (u32)k, 2);
            for (int i = 0; i < k && !s[6].over; i++) put(&o->glyf, get(&s[6], 1), 1);
            /* the plainest way of writing them: it is not kept anywhere */
            for (int i = 0; i < xs.n; i++) put(&o->glyf, on.v[i] | (i == 0 && overlap.p && overlap.p[g >> 3] & 0x80 >> (g & 7) ? 0x40u : 0), 1);
            for (int i = 0; i < xs.n; i++) put(&o->glyf, (u32)xs.v[i] & 0xFFFF, 2);
            for (int i = 0; i < ys.n; i++) put(&o->glyf, (u32)ys.v[i] & 0xFFFF, 2);
        }
        while (o->glyf.n & 3) put(&o->glyf, 0, 1);
        for (int i = 0; i < 7; i++) ok &= !s[i].over;
        ok &= o->glyf.n < MOST;
    }
    put(&o->loca, (u32)o->glyf.n, 4);
    vec_free(&xs);
    vec_free(&ys);
    vec_free(&ends);
    vec_free(&on);
    return ok;
}

/* ---- the file again ---- */

typedef struct { char tag[4]; const u8 *p; size_t n; StrBuf own; bool changed; size_t at; } Table;

static Table *table(Table *t, int n, const char *tag)
{
    for (int i = 0; i < n; i++) if (!memcmp(t[i].tag, tag, 4)) return &t[i];
    return NULL;
}

/* The side bearings that were left out are where each outline begins. */
static bool metrics(Table *t, const Table *hhea, const Outlines *o)
{
    In s = { t->p, t->n, 0, false };
    int flags = (int)get(&s, 1), wide = hhea && hhea->n >= 36 ? hhea->p[34] << 8 | hhea->p[35] : 0;
    if (!wide || wide > o->glyphs || !o->loca.n) return false;
    In advance = part(&s, 1, (size_t)wide * 2), side = part(&s, 1 + (size_t)wide * 2, s.n - imin((int)s.n, 1 + wide * 2));
    for (int g = 0; g < o->glyphs; g++) {
        u32 v = 0;
        if (g < wide) put(&t->own, get(&advance, 2), 2);
        if (flags & (g < wide ? 1 : 2)) {
            In l = { (const u8 *)o->loca.s, o->loca.n, (size_t)g * 4, false };
            u32 a = get(&l, 4), b = get(&l, 4);
            if (b > a) { In q = { (const u8 *)o->glyf.s, o->glyf.n, a + 2, false }; v = get(&q, 2); }
        } else v = get(&side, 2);
        put(&t->own, v, 2);
    }
    return !advance.over && !side.over;
}

static void head_of(StrBuf *b, u32 flavor, int n)
{
    int log = 0;
    while (2 << log <= n) log++;
    put(b, flavor, 4);
    put(b, (u32)n, 2);
    put(b, 16u << log, 2);
    put(b, (u32)log, 2);
    put(b, (u32)(n * 16 - (16 << log)), 2);
}

static void record(StrBuf *b, const Table *t) { sb_add(b, t->tag, 4); put(b, 0, 4); put(b, (u32)t->at, 4); put(b, (u32)t->n, 4); }

static void bodies(StrBuf *b, Table *t, int n, bool long_places)
{
    for (int i = 0; i < n; i++) {
        while (b->n & 3) put(b, 0, 1);
        t[i].at = b->n;
        sb_add(b, (const char *)t[i].p, t[i].n);
        if (long_places && !memcmp(t[i].tag, "head", 4) && t[i].n >= 52) { b->s[t[i].at + 50] = 0; b->s[t[i].at + 51] = 1; }
    }
}

static u8 *woff1(In s, size_t *out)
{
    u32 flavor = get(&s, 4);
    get(&s, 4);
    int n = (int)get(&s, 2);
    Table *t = mem_alloc((size_t)(n + 1) * sizeof *t);
    bool ok = n > 0;
    size_t all = 0;
    s.at = 44;
    for (int i = 0; i < n && ok; i++) {
        u32 tag = get(&s, 4), at = get(&s, 4), packed_ = get(&s, 4), size = get(&s, 4);
        In body = part(&s, at, packed_);
        get(&s, 4);
        for (int k = 0; k < 4; k++) t[i].tag[k] = (char)(tag >> (24 - k * 8));
        ok = !s.over && !body.over && (all += size) < MOST;
        if (!ok) break;
        t[i].n = size;
        t[i].p = body.p;
        if (packed_ >= size) continue;
        t[i].own.s = mem_alloc((size_t)size + 1);
        t[i].p = (u8 *)t[i].own.s;
        ok = packed_ > 6 && inflate_exact((u8 *)t[i].own.s, size, body.p + 2, packed_ - 2);
    }
    StrBuf b = { 0 };
    if (ok) {
        head_of(&b, flavor, n);
        for (int i = 0; i < n; i++) record(&b, &t[i]);
        bodies(&b, t, n, false);
        for (int i = 0; i < n; i++) set32(&b, 12 + (size_t)i * 16 + 8, (u32)t[i].at);
    }
    for (int i = 0; i < n; i++) mem_free(t[i].own.s);
    mem_free(t);
    *out = b.n;
    return (u8 *)b.s;
}

static u32 base128(In *s)
{
    u32 v = 0;
    for (int i = 0; i < 5; i++) {
        u32 b = get(s, 1);
        if ((!i && b == 0x80) || v >> 25) break;
        v = v << 7 | (b & 127);
        if (!(b & 128)) return v;
    }
    s->over = true;
    return 0;
}

static const char tags[] = "cmapheadhheahmtxmaxpnameOS/2postcvt fpgmglyflocaprepCFF VORGEBDTEBLCgasphdmxkernLTSHPCLTVDMXvheavmtxBASEGDEFGPOSGSUBEBSCJSTFMATHCBDTCBLCCOLRCPALSVG sbixacntavarbdatblocbslncvarfdscfeatfmtxfvargvarhstyjustlcarmortmorxopbdproptrakZapfSilfGlatGlocFeatSill";

static u8 *woff2(In s, size_t *out)
{
    u32 flavor = get(&s, 4);
    get(&s, 4);
    int n = (int)get(&s, 2);
    get(&s, 2);
    get(&s, 4);
    size_t packed_ = get(&s, 4), all = 0, at = 0;
    bool many = flavor == 0x74746366, ok = n > 0, long_places = false;
    Table *t = mem_alloc((size_t)(n + 1) * sizeof *t);
    size_t *size = mem_alloc((size_t)(n + 1) * sizeof *size);
    s.at = 48;
    for (int i = 0; i < n && !s.over; i++) {
        u32 f = get(&s, 1), known = f & 63, way = f >> 6;
        if (known == 63) for (int k = 0; k < 4; k++) t[i].tag[k] = (char)get(&s, 1); else memcpy(t[i].tag, tags + known * 4, 4);
        bool outline = !memcmp(t[i].tag, "glyf", 4) || !memcmp(t[i].tag, "loca", 4);
        size[i] = base128(&s);
        t[i].n = size[i];
        t[i].changed = outline ? way != 3 : way != 0;
        if (t[i].changed) size[i] = base128(&s);
        all += size[i];
    }
    /* the fonts of a collection, each one with the tables it uses */
    VEC(int) use = { 0 };
    VEC(int) first = { 0 };
    VEC(u32) kind = { 0 };
    if (many && !s.over) {
        get(&s, 4);
        int fonts = short_(&s);
        for (int f = 0; f < fonts && !s.over; f++) {
            int k = short_(&s);
            vec_push(&kind, get(&s, 4));
            vec_push(&first, use.n);
            for (int i = 0; i < k && !s.over; i++) { int q = short_(&s); if (q >= n) s.over = true; vec_push(&use, q); }
        }
        vec_push(&first, use.n);
    }
    In body = part(&s, s.at, packed_);
    size_t words_n = 0, got = 0;
    const u8 *words = (const u8 *)resource_get("BROTLI_WORDS", &words_n);
    u8 *data = !s.over && !body.over && all < MOST && words_n == 122784 ? brotli_read(body.p, body.n, all, words, &got) : NULL;
    ok = data && got == all;
    for (int i = 0; i < n && ok; i++) { t[i].p = data + at; at += size[i]; }
    Outlines o = { 0 };
    for (int i = 0; i < n && ok; i++) {
        if (!t[i].changed) { t[i].n = size[i]; continue; }
        t[i].n = 0;
        if (!memcmp(t[i].tag, "glyf", 4)) {
            o = (Outlines){ 0 };
            Table *places = table(t + i, n - i, "loca");        /* after it, but not always the next one */
            ok = outlines((In){ t[i].p, size[i], 0, false }, &o);
            long_places = true;
            t[i].own = o.glyf;
            if (places && !places->own.s) places->own = o.loca; else { sb_free(&o.loca); ok = false; }
        }
    }
    for (int i = 0; i < n && ok; i++)
        if (t[i].changed && !memcmp(t[i].tag, "hmtx", 4)) { Table q = t[i]; q.n = size[i]; ok = metrics(&q, table(t, n, "hhea"), &o); t[i].own = q.own; }
        else if (t[i].changed && !t[i].own.s && memcmp(t[i].tag, "glyf", 4)) ok = false;
    for (int i = 0; i < n && ok; i++) if (t[i].changed) { t[i].p = (u8 *)t[i].own.s; t[i].n = t[i].own.n; }
    StrBuf b = { 0 };
    if (ok && !many) {
        head_of(&b, flavor, n);
        for (int i = 0; i < n; i++) record(&b, &t[i]);
        bodies(&b, t, n, long_places);
        for (int i = 0; i < n; i++) set32(&b, 12 + (size_t)i * 16 + 8, (u32)t[i].at);
    } else if (ok) {
        put(&b, flavor, 4);
        put(&b, 0x10000, 4);
        put(&b, (u32)kind.n, 4);
        for (int i = 0; i < kind.n; i++) put(&b, 0, 4);
        bodies(&b, t, n, long_places);
        while (b.n & 3) put(&b, 0, 1);
        for (int f = 0; f < kind.n; f++) {
            set32(&b, 12 + (size_t)f * 4, (u32)b.n);
            head_of(&b, kind.v[f], first.v[f + 1] - first.v[f]);
            for (int i = first.v[f]; i < first.v[f + 1]; i++) record(&b, &t[use.v[i]]);
        }
    }
    for (int i = 0; i < n; i++) mem_free(t[i].own.s);
    vec_free(&use);
    vec_free(&first);
    vec_free(&kind);
    mem_free(data);
    mem_free(size);
    mem_free(t);
    *out = b.n;
    return (u8 *)b.s;
}

u8 *woff_read(const u8 *p, size_t n, size_t *out)
{
    In s = { p, n, 4, false };
    if (n < 48 || memcmp(p, "wOF", 3)) return NULL;
    return p[3] == 'F' ? woff1(s, out) : p[3] == '2' ? woff2(s, out) : NULL;
}
