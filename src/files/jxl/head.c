#include "files/jxl/frame.h"
#include "files/jxl/tables.h"

float half_read(Bits *b)
{
    u32 v = bits_get(b, 16);
    int e = (int)(v >> 10 & 31);
    float f = e ? ldexpf((float)(1024 + (v & 1023)), e - 25) : ldexpf((float)(v & 1023), -24);
    if (e == 31) { b->over = true; f = 0; }
    return v >> 15 ? -f : f;
}

static int kind_read(Bits *b) { return (int)bits_pick(b, 0, 0, 1, 0, 2, 4, 18, 6); }

static int by_shape(int h, int shape)
{
    static const u8 a[8] = { 0, 1, 12, 4, 3, 16, 5, 2 }, b[8] = { 1, 1, 10, 3, 2, 9, 4, 1 };
    return (int)((i64)h * a[shape] / b[shape]);
}

static void size_read(Bits *b, int *w, int *h)
{
    bool small = bits_get(b, 1);
#define SIDE() (small ? ((int)bits_get(b, 5) + 1) * 8 : (int)bits_pick(b, 1, 9, 1, 13, 1, 18, 1, 30))
    *h = SIDE();
    int shape = (int)bits_get(b, 3);
    *w = shape ? by_shape(*h, shape) : SIDE();
}

static Depth depth_read(Bits *b)
{
    Depth d = { 8, 0, bits_get(b, 1) };
    if (d.real) { d.bits = (int)bits_pick(b, 32, 0, 16, 0, 24, 0, 1, 6); d.power = 1 + (int)bits_get(b, 4); }
    else d.bits = (int)bits_pick(b, 8, 0, 10, 0, 12, 0, 1, 6);
    if (d.bits > 32 || (d.real && (d.power < 2 || d.power > 8 || d.bits - d.power < 3))) b->over = true;
    return d;
}

static double place_read(Bits *b) { return signed_of(bits_pick(b, 0, 19, 524288, 19, 1048576, 20, 2097152, 21)) / 1e6; }

u64 long_read(Bits *b)
{
    int k = (int)bits_get(b, 2);
    if (k < 3) return !k ? 0 : k == 1 ? 1 + bits_get(b, 4) : 17 + bits_get(b, 8);
    u64 v = bits_get(b, 12);
    for (int s = 12; bits_get(b, 1); s += 8) {
        if (s == 60) { v |= (u64)bits_get(b, 4) << 60; break; }
        v |= (u64)bits_get(b, 8) << s;
    }
    return v;
}

void more_skip(Bits *b)
{
    u64 which = long_read(b), n = 0;
    for (int i = 0; i < 64; i++) if (which >> i & 1) n += long_read(b);
    if (n > (u64)(b->end - b->p) * 8 + 64) { b->over = true; return; }
    for (; n > 32; n -= 32) bits_get(b, 32);
    bits_get(b, (int)n);
}

static void color_read(Bits *b, Head *h)
{
    h->white = h->primaries = 1;
    h->curve = 13;
    if (bits_get(b, 1)) return;
    h->icc = bits_get(b, 1);
    int space = kind_read(b);
    h->grey = space == 1;
    if (h->icc) return;
    if (space != 2) {
        h->white = kind_read(b);
        if (h->white == 2) for (int i = 0; i < 2; i++) h->wxy[i] = place_read(b);
        if (space != 1) { h->primaries = kind_read(b); if (h->primaries == 2) for (int i = 0; i < 6; i++) h->pxy[i] = place_read(b); }
        if (bits_get(b, 1)) { h->curve = 0; h->gamma = bits_get(b, 24) / 1e7; if (h->gamma <= 0 || h->gamma > 1) b->over = true; } else h->curve = kind_read(b);
    }
    kind_read(b);
}

bool head_read(Bits *b, Head *h)
{
    static const float opsin[9] = { 11.031566901960783f, -9.866943921568629f, -.16462299647058826f, -3.254147380392157f, 4.418770392156863f, -.16462299647058826f, -3.6588512862745097f, 2.7129230470588235f, 1.9459282392156863f };
    static const float near1[4] = { 1 - .05465007330715401f, 1 - .07005449891748593f, 1 - .049935103337343655f, .145f };
    memset(h, 0, sizeof *h);
    h->depth.bits = 8;
    h->xyb = true;
    h->white = h->primaries = 1;
    h->curve = 13;
    h->nits = 255;
    h->turn = 1;
    memcpy(h->opsin, opsin, sizeof opsin);
    memcpy(h->quant, near1, sizeof near1);
    for (int i = 0; i < 3; i++) h->bias[i] = -.0037930732552754493f;
    memcpy(h->up2, jxl_up2, sizeof jxl_up2);
    memcpy(h->up4, jxl_up4, sizeof jxl_up4);
    memcpy(h->up8, jxl_up8, sizeof jxl_up8);
    if (bits_get(b, 16) != 0x0AFF) return false;
    size_read(b, &h->w, &h->h);
    if (!bits_get(b, 1)) {
        bool more = bits_get(b, 1);
        if (more) {
            int w, k;
            h->turn = 1 + (int)bits_get(b, 3);
            if (bits_get(b, 1)) size_read(b, &w, &k);
            if ((h->preview = bits_get(b, 1))) {
                bool small = bits_get(b, 1);
#define TINY() (int)(small ? 8 * bits_pick(b, 16, 0, 32, 0, 1, 5, 33, 9) : bits_pick(b, 1, 6, 65, 8, 321, 10, 1345, 12))
                h->ph = TINY();
                k = (int)bits_get(b, 3);
                h->pw = k ? by_shape(h->ph, k) : TINY();
            }
            if ((h->moves = bits_get(b, 1))) {
                bits_pick(b, 100, 0, 1000, 0, 1, 10, 1, 30);
                bits_pick(b, 1, 0, 1001, 0, 1, 8, 1, 10);
                bits_pick(b, 0, 0, 0, 3, 0, 16, 0, 32);
                h->timecodes = bits_get(b, 1);
            }
        }
        h->depth = depth_read(b);
        bits_get(b, 1);
        h->extras = (int)bits_pick(b, 0, 0, 1, 0, 2, 4, 1, 12);
        if (b->over || h->extras > 256) return false;
        h->extra = mem_alloc((size_t)(h->extras + 1) * sizeof *h->extra);
        for (int i = 0; i < h->extras; i++) {
            Extra *e = &h->extra[i];
            e->depth.bits = 8;
            if (bits_get(b, 1)) continue;
            e->kind = kind_read(b);
            e->depth = depth_read(b);
            e->shift = (int)bits_pick(b, 0, 0, 3, 0, 4, 0, 1, 3);
            for (int n = (int)bits_pick(b, 0, 0, 0, 4, 16, 5, 48, 10); n > 0; n--) bits_get(b, 8);
            if (e->kind == EXTRA_ALPHA) e->premultiplied = bits_get(b, 1);
            if (e->kind == EXTRA_SPOT) for (int k = 0; k < 4; k++) e->spot[k] = half_read(b);
            if (e->kind == 5) bits_pick(b, 1, 0, 0, 2, 3, 4, 19, 8);
        }
        h->xyb = bits_get(b, 1);
        color_read(b, h);
        if (more && !bits_get(b, 1)) { h->nits = half_read(b); half_read(b); bits_get(b, 1); half_read(b); if (!(h->nits > 0)) return false; }
        more_skip(b);
    }
    if (!bits_get(b, 1)) {
        if (h->xyb && !bits_get(b, 1)) {
            for (int i = 0; i < 9; i++) h->opsin[i] = half_read(b);
            for (int i = 0; i < 3; i++) h->bias[i] = half_read(b);
            for (int i = 0; i < 4; i++) h->quant[i] = half_read(b);
        }
        int own = (int)bits_get(b, 3);
        if (own & 1) for (int i = 0; i < 15; i++) h->up2[i] = half_read(b);
        if (own & 2) for (int i = 0; i < 55; i++) h->up4[i] = half_read(b);
        if (own & 4) for (int i = 0; i < 210; i++) h->up8[i] = half_read(b);
    }
    return !b->over;
}

void head_free(Head *h) { mem_free(h->extra); h->extra = NULL; }

/* ---- the profile, that is guessed too ---- */

typedef struct { const u8 *p; size_t at, end; bool bad; } In;

static size_t number(In *s)
{
    u64 v = 0;
    for (int k = 0; k < 63; k += 7) {
        if (s->at >= s->end) { s->bad = true; return 0; }
        u8 c = s->p[s->at++];
        v |= (u64)(c & 127) << k;
        if (!(c & 128)) return v > 1u << 28 ? (s->bad = true, 0) : (size_t)v;
    }
    s->bad = true;
    return 0;
}

static void add32(StrBuf *o, size_t v) { char c[4] = { (char)(v >> 24), (char)(v >> 16), (char)(v >> 8), (char)v }; sb_add(o, c, 4); }

static bool take(In *s, StrBuf *o, size_t n)
{
    if (n > s->end - s->at) { s->bad = true; return false; }
    sb_add(o, (const char *)s->p + s->at, n);
    s->at += n;
    return true;
}

static void shuffle(const u8 *p, size_t n, size_t wide, u8 *o)
{
    size_t row = (n + wide - 1) / wide, first = 0, k = 0;
    for (size_t i = 0; i < n; i++) { o[i] = p[k]; if ((k += row) >= n) k = ++first; }
}

static bool profile(const u8 *p, size_t n, StrBuf *o)
{
    static const char names[17][5] = { "cprt", "wtpt", "bkpt", "rXYZ", "gXYZ", "bXYZ", "kXYZ", "rTRC", "gTRC", "bTRC", "kTRC", "chad", "desc", "chrm", "dmnd", "dmdd", "lumi" };
    static const char kinds[8][5] = { "XYZ ", "desc", "text", "mluc", "para", "curv", "sf32", "gbd " };
    In c = { p, 0, n, false };
    size_t size = number(&c), orders = number(&c);
    if (c.bad || orders > n - c.at) return false;
    In d = { p, c.at + orders, n, false };
    c.end = c.at + orders;
    u8 g[128] = { (u8)(size >> 24), (u8)(size >> 16), (u8)(size >> 8), (u8)size, 0, 0, 0, 0, 4 };
    memcpy(g + 12, "mntrRGB XYZ ", 12);
    memcpy(g + 36, "acsp", 4);
    memcpy(g + 70, "\xF6\xD6\0\1\0\0\0\0\xD3\x2D", 10);
    for (size_t i = 0; i < 128 && i < size; i++) {
        if (i == 8) memcpy(g + 80, o->s + 4, 4);
        if (i == 41) { if (o->s[40] == 'A') memcpy(g + 41, "PPL", 3); if (o->s[40] == 'M') memcpy(g + 41, "SFT", 3); }
        if (i == 42 && o->s[40] == 'S') { if (o->s[41] == 'G') memcpy(g + 42, "I ", 2); if (o->s[41] == 'U') memcpy(g + 42, "NW", 2); }
        if (d.at >= d.end) return false;
        char v = (char)(d.p[d.at++] + g[i]);
        sb_add(o, &v, 1);
    }
    if (o->n >= size) return true;
    size_t tags = number(&c);
    if (tags) {
        size_t from = 128 + --tags * 12, len = 0;
        add32(o, tags);
        while (o->n < size && c.at < c.end) {
            int k = c.p[c.at++], t = k & 63;
            char name[5] = { 0 };
            if (!t) break;
            if (t == 1) { if (d.end - d.at < 4) return false; memcpy(name, d.p + d.at, 4); d.at += 4; }
            else if (t < 4) memcpy(name, t == 2 ? "rTRC" : "rXYZ", 4);
            else if (t < 21) memcpy(name, names[t - 4], 4);
            else return false;
            size_t at = from + len;
            if (!memcmp(name + 1, "XYZ", 3) || !strcmp(name, "wtpt") || !strcmp(name, "bkpt") || !strcmp(name, "lumi")) len = 20;
            if (k & 64) at = number(&c);
            if (k & 128) len = number(&c);
            if (c.bad) return false;
            for (int i = 0; i < (t == 2 || t == 3 ? 3 : 1); i++) {
                if (i) name[0] = i == 1 ? 'g' : 'b';
                sb_add(o, name, 4);
                add32(o, t == 3 ? at + len * (size_t)i : at);
                add32(o, len);
            }
            from = at;
        }
    }
    while (o->n < size && c.at < c.end && !c.bad && !d.bad) {
        int k = c.p[c.at++];
        if (k == 1) take(&d, o, number(&c));
        else if (k == 2 || k == 3 || k == 4) {
            int flags = 0;
            size_t wide = k == 2 ? 2 : 4, row;
            if (k == 4) { if (c.at >= c.end) return false; flags = c.p[c.at++]; wide = (size_t)(flags & 3) + 1; }
            row = flags & 16 ? number(&c) : wide;
            size_t many = number(&c), from = o->n;
            if (wide == 3 || c.bad || many > d.end - d.at || (k == 4 && ((flags >> 2 & 3) == 3 || row < wide || row * 4 >= from))) return false;
            u8 *t = mem_alloc(many + 1);
            shuffle(d.p + d.at, many, wide, t);
            d.at += many;
            for (size_t i = 0; k == 4 && i < many; i++) {
                size_t at = from + i / wide * wide;
                u32 q[3] = { 0 };
                /* those of this same number are not there yet, but the ones before are */
                for (int j = 0; j < 3; j++) for (size_t z = 0; z < wide; z++) q[j] = q[j] << 8 | (u8)o->s[at - row * (size_t)(j + 1) + z];
                u32 v = (flags >> 2 & 3) == 0 ? q[0] : (flags >> 2 & 3) == 1 ? 2 * q[0] - q[1] : 3 * q[0] - 3 * q[1] + q[2];
                char z = (char)(t[i] + (u8)(v >> 8 * (wide - 1 - i % wide)));
                sb_add(o, &z, 1);
            }
            if (k != 4) sb_add(o, (char *)t, many);
            mem_free(t);
        } else if (k == 10) { sb_add(o, "XYZ \0\0\0\0", 8); take(&d, o, 12); }
        else if (k >= 16 && k < 24) { sb_add(o, kinds[k - 16], 4); sb_add(o, "\0\0\0\0", 4); }
        else return false;
    }
    return !c.bad && !d.bad && o->n == size;
}

static int around(u32 a, u32 b)
{
#define LETTER(c) (((c) >= 'a' && (c) <= 'z') || ((c) >= 'A' && (c) <= 'Z'))
#define DIGIT(c) (((c) >= '0' && (c) <= '9') || (c) == '.' || (c) == ',')
    int x = LETTER(a) ? 0 : DIGIT(a) ? 1 : a == 0 ? 2 : a == 1 ? 3 : a < 16 ? 4 : a == 255 ? 6 : a > 240 ? 5 : 7;
    int y = LETTER(b) ? 0 : DIGIT(b) ? 1 : b < 16 ? 2 : b > 240 ? 3 : 4;
    return 1 + x + y * 8;
}

/* False only when what comes after cannot be read: a profile that makes no sense is left empty. */
bool head_icc(Bits *b, StrBuf *out)
{
    u64 n = long_read(b);
    Codes c;
    Reader r;
    if (b->over || n > 1u << 28 || !codes_read(b, 41, &c)) { if (!b->over && n <= 1u << 28) codes_free(&c); return false; }
    reader_start(&r, &c, b, 0);
    StrBuf e = { 0 };
    for (u64 i = 0; i < n && !b->over; i++) {
        char v = (char)reader_get(&r, i > 128 ? around((u8)e.s[i - 1], (u8)e.s[i - 2]) : 0);
        sb_add(&e, &v, 1);
    }
    reader_end(&r);
    codes_free(&c);
    if (!b->over && e.n && !profile((const u8 *)e.s, e.n, out)) out->n = 0;
    sb_free(&e);
    return !b->over;
}
