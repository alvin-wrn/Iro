#include "gfx/font_data.h"
#include "core/str.h"
#include "platform/win.h"

static u32 table(const Font *f, u32 base, const char *tag)
{
    int n = (int)r16(f, base + 4);
    for (int i = 0; i < n; i++) {
        size_t e = base + 12 + (size_t)i * 16;
        if (e + 16 <= f->n && !memcmp(f->d + e, tag, 4)) return r32(f, e + 8);
    }
    return 0;
}

static void pick_cmap(Font *f, u32 at)
{
    int n = (int)r16(f, at + 2), best = 0;
    for (int i = 0; i < n; i++) {
        size_t e = at + 4 + (size_t)i * 8;
        u32 platform = r16(f, e), enc = r16(f, e + 2), sub = at + r32(f, e + 4);
        int format = (int)r16(f, sub);
        bool symbol = platform == 3 && enc == 0, unicode = platform == 0 || symbol || (platform == 3 && (enc == 1 || enc == 10));
        if (symbol && best) continue;
        if (f->symbol && !symbol && unicode) best = 0;      /* any other is better */
        if (!unicode || (format != 4 && format != 12) || format <= best) continue;
        best = f->cmap_format = format;
        f->cmap = sub;
        f->symbol = symbol;
    }
}

Font *font_open(const char *path, int face)
{
    wchar_t *w = utf8_to_wide(path);
    HANDLE file = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    mem_free(w);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER size = { 0 };
    GetFileSizeEx(file, &size);
    HANDLE map = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
    const u8 *d = map ? MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0) : NULL;
    if (map) CloseHandle(map);
    CloseHandle(file);
    if (!d) return NULL;

    Font *f = font_open_memory(d, (size_t)size.QuadPart, face);
    if (f) f->mapped = true; else UnmapViewOfFile(d);
    return f;
}

int font_faces(const void *d, size_t n)
{
    Font f = { .d = d, .n = n };
    return n > 16 && !memcmp(d, "ttcf", 4) ? iclamp((int)r32(&f, 8), 0, 256) : 1;
}

Font *font_open_memory(const void *d, size_t n, int face)
{
    Font *f = mem_alloc(sizeof *f);
    f->d = d;
    f->n = n;
    u32 base = 0;
    if (f->n > 16 && !memcmp(d, "ttcf", 4)) base = r32(f, 12 + 4 * (size_t)(face < (int)r32(f, 8) ? face : 0));
    u32 head = table(f, base, "head"), hhea = table(f, base, "hhea"), maxp = table(f, base, "maxp");
    u32 cmap = table(f, base, "cmap"), kern = table(f, base, "kern"), gpos = table(f, base, "GPOS");
    f->glyf = table(f, base, "glyf");
    f->loca = table(f, base, "loca");
    f->hmtx = table(f, base, "hmtx");
    f->cff = table(f, base, "CFF ");
    f->name = table(f, base, "name");
    f->os2 = table(f, base, "OS/2");
    if (cmap) pick_cmap(f, cmap);
    if (f->glyf && f->loca) f->cff = 0;
    else if (f->cff && !cff_open(f)) f->cff = 0;
    if (!head || !hhea || !maxp || !((f->glyf && f->loca) || f->cff) || !f->hmtx || !f->cmap) { font_close(f); return NULL; }
    f->units = imax(1, (int)r16(f, head + 18));
    f->long_loca = r16(f, head + 50) != 0;
    f->ascent = s16(f, hhea + 4);
    f->descent = s16(f, hhea + 6);
    f->gap = imax(0, s16(f, hhea + 8));
    f->hmetrics = imax(1, (int)r16(f, hhea + 34));
    f->glyphs = (int)r16(f, maxp + 4);
    if (kern && r16(f, kern) == 0 && r16(f, kern + 2) > 0 && (r16(f, kern + 8) & 0xFF01) == 1) {
        f->kern_pairs = (int)r16(f, kern + 10);
        f->kern = kern + 18;
    } else if (gpos) kern_open(f, gpos);
    u32 gsub = table(f, base, "GSUB");
    if (gsub) stand_open(f, gsub);
    return f;
}
void font_close(Font *f)
{
    if (!f) return;
    if (f->mapped) UnmapViewOfFile(f->d);
    mem_free(f);
}

static int glyph(const Font *f, u32 cp)
{
    if (f->cmap_format == 12) {
        u32 lo = 0, hi = r32(f, f->cmap + 12);
        while (lo < hi) {
            u32 mid = (lo + hi) / 2;
            size_t g = f->cmap + 16 + (size_t)mid * 12;
            if (cp < r32(f, g)) hi = mid;
            else if (cp > r32(f, g + 4)) lo = mid + 1;
            else return (int)(r32(f, g + 8) + cp - r32(f, g));
        }
        return 0;
    }
    if (cp > 0xFFFF) return 0;
    u32 seg = r16(f, f->cmap + 6) / 2, lo = 0, hi = seg;
    size_t ends = f->cmap + 14, starts = ends + seg * 2 + 2, deltas = starts + seg * 2, ranges = deltas + seg * 2;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if (cp > r16(f, ends + mid * 2)) lo = mid + 1; else hi = mid;
    }
    if (lo >= seg || cp < r16(f, starts + lo * 2)) return 0;
    u32 delta = r16(f, deltas + lo * 2), range = r16(f, ranges + lo * 2);
    if (!range) return (int)((cp + delta) & 0xFFFF);
    u32 g = r16(f, ranges + lo * 2 + range + (cp - r16(f, starts + lo * 2)) * 2);
    return g ? (int)((g + delta) & 0xFFFF) : 0;
}

int font_glyph(const Font *f, u32 cp)
{
    int g = glyph(f, cp);
    return g || !f->symbol || cp > 0xFF ? g : glyph(f, 0xF000 + cp);
}

float font_scale(const Font *f, float px) { return px / (float)f->units; }
bool font_is_symbols(const Font *f) { return f->symbol; }
int font_ascent(const Font *f) { return f->ascent; }
int font_descent(const Font *f) { return f->descent; }
int font_gap(const Font *f) { return f->gap; }
int font_units(const Font *f) { return f->units; }

int font_advance(const Font *f, int g)
{
    return (int)r16(f, f->hmtx + (size_t)imin(g, f->hmetrics - 1) * 4);
}

int font_kern(const Font *f, int left, int right)
{
    if (f->npairs) return kern_pair(f, left, right);
    u32 want = (u32)left << 16 | (u32)right;
    int lo = 0, hi = f->kern_pairs;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        size_t p = f->kern + (size_t)mid * 6;
        u32 k = r32(f, p);
        if (k == want) return s16(f, p + 4);
        if (k < want) lo = mid + 1; else hi = mid;
    }
    return 0;
}

typedef struct { float a, b, c, d, e, f; } Mat;

static Pt apply(Mat m, float x, float y) { return (Pt){ m.a * x + m.c * y + m.e, m.b * x + m.d * y + m.f }; }

static void contour(Path *out, const Pt *p, const u8 *on, int n)
{
    if (n < 2) return;
    int s = 0;
    while (s < n && !on[s]) s++;
    Pt first = s < n ? p[s] : (Pt){ (p[0].x + p[n - 1].x) / 2, (p[0].y + p[n - 1].y) / 2 };
    int from = s < n ? s + 1 : 0, count = s < n ? n - 1 : n;
    path_move(out, first.x, first.y);
    bool pending = false;
    Pt c = first;
    for (int i = 0; i < count; i++) {
        int k = (from + i) % n;
        if (on[k]) {
            if (pending) path_quad(out, c.x, c.y, p[k].x, p[k].y);
            else path_line(out, p[k].x, p[k].y);
            pending = false;
        } else {
            if (pending) path_quad(out, c.x, c.y, (c.x + p[k].x) / 2, (c.y + p[k].y) / 2);
            c = p[k];
            pending = true;
        }
    }
    if (pending) path_quad(out, c.x, c.y, first.x, first.y);
    path_close(out);
}

static size_t glyph_at(const Font *f, int g, size_t *len)
{
    if (g < 0 || g >= f->glyphs) return 0;
    size_t i = (size_t)g;
    size_t a = f->long_loca ? r32(f, f->loca + i * 4) : r16(f, f->loca + i * 2) * 2u;
    size_t b = f->long_loca ? r32(f, f->loca + i * 4 + 4) : r16(f, f->loca + i * 2 + 2) * 2u;
    if (b <= a) return 0;
    *len = b - a;
    return f->glyf + a;
}

static void outline(const Font *f, int g, Mat m, Path *out, int depth)
{
    size_t len, o = glyph_at(f, g, &len);
    if (!o || depth > 6) return;
    int nc = s16(f, o);
    size_t p = o + 10;
    if (nc < 0) {
        for (u32 flags = 0x20; flags & 0x20;) {
            flags = r16(f, p);
            int child = (int)r16(f, p + 2);
            Mat c = { 1, 0, 0, 1, 0, 0 };
            p += 4;
            if (flags & 1) { c.e = (float)s16(f, p); c.f = (float)s16(f, p + 2); p += 4; }
            else { c.e = (float)(int8_t)r8(f, p); c.f = (float)(int8_t)r8(f, p + 1); p += 2; }
            if (!(flags & 2)) c.e = c.f = 0;
            if (flags & 8) { c.a = c.d = (float)s16(f, p) / 16384; p += 2; }
            else if (flags & 0x40) { c.a = (float)s16(f, p) / 16384; c.d = (float)s16(f, p + 2) / 16384; p += 4; }
            else if (flags & 0x80) {
                c.a = (float)s16(f, p) / 16384; c.b = (float)s16(f, p + 2) / 16384;
                c.c = (float)s16(f, p + 4) / 16384; c.d = (float)s16(f, p + 6) / 16384;
                p += 8;
            }
            Pt t = apply(m, c.e, c.f);
            Mat r = { m.a * c.a + m.c * c.b, m.b * c.a + m.d * c.b, m.a * c.c + m.c * c.d, m.b * c.c + m.d * c.d, t.x, t.y };
            outline(f, child, r, out, depth + 1);
            if (p >= f->n) return;
        }
        return;
    }
    if (!nc) return;
    int n = (int)r16(f, p + (size_t)(nc - 1) * 2) + 1;
    size_t ends = p;
    p += (size_t)nc * 2;
    p += 2 + r16(f, p);         /* hinting instructions are not used */
    if ((size_t)n > len * 256) return;
    u8 *fl = mem_alloc((size_t)n), *on = mem_alloc((size_t)n);
    Pt *pt = mem_alloc((size_t)n * sizeof *pt);
    for (int i = 0; i < n;) {
        u8 v = (u8)r8(f, p++);
        int rep = v & 8 ? (int)r8(f, p++) : 0;
        for (; rep >= 0 && i < n; rep--) fl[i++] = v;
    }
    int x = 0, y = 0;
    for (int i = 0; i < n; i++) {
        if (fl[i] & 2) { int d = (int)r8(f, p++); x += fl[i] & 16 ? d : -d; }
        else if (!(fl[i] & 16)) { x += s16(f, p); p += 2; }
        pt[i].x = (float)x;
    }
    for (int i = 0; i < n; i++) {
        if (fl[i] & 4) { int d = (int)r8(f, p++); y += fl[i] & 32 ? d : -d; }
        else if (!(fl[i] & 32)) { y += s16(f, p); p += 2; }
        pt[i] = apply(m, pt[i].x, (float)y);
        on[i] = fl[i] & 1;
    }
    for (int i = 0, start = 0; i < nc; i++) {
        int end = (int)r16(f, ends + (size_t)i * 2);
        if (end < start || end >= n) break;
        contour(out, pt + start, on + start, end - start + 1);
        start = end + 1;
    }
    mem_free(fl);
    mem_free(on);
    mem_free(pt);
}

bool font_outline(const Font *f, int g, Path *out, float box[4])
{
    if (f->cff) cff_outline(f, g, out);
    else outline(f, g, (Mat){ 1, 0, 0, 1, 0, 0 }, out, 0);
    if (!out->pt.n) return false;
    size_t len, at = f->cff ? 0 : glyph_at(f, g, &len);
    if (at) {                       /* where it begins is said apart, and that is what counts */
        int left = s16(f, f->hmtx + (g < f->hmetrics ? (size_t)g * 4 + 2 : (size_t)f->hmetrics * 4 + (size_t)(g - f->hmetrics) * 2)) - s16(f, at + 2);
        for (int i = 0; left && i < out->pt.n; i++) out->pt.v[i].x += (float)left;
        for (int i = 0; left && i < out->piece.n; i++) for (int k = 0; k < 3; k++) out->piece.v[i].p[k].x += (float)left;
    }
    box[0] = box[2] = out->pt.v[0].x;
    box[1] = box[3] = out->pt.v[0].y;
    for (int i = 1; i < out->pt.n; i++) {
        Pt q = out->pt.v[i];
        box[0] = fmin2(box[0], q.x); box[1] = fmin2(box[1], q.y);
        box[2] = fmax2(box[2], q.x); box[3] = fmax2(box[3], q.y);
    }
    return true;
}
