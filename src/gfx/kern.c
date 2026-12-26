/* Kerning as newer fonts write it: the pairs of the "GPOS" table. */
#include "gfx/font_data.h"

static int find(const Font *f, u32 at, int g, bool classes)     /* a coverage: its place, or -1. Classes: which one, or 0 */
{
    int format = (int)r16(f, at), none = classes ? 0 : -1;
    if (classes && format == 1) {
        int first = (int)r16(f, at + 2), n = (int)r16(f, at + 4);
        return g >= first && g < first + n ? (int)r16(f, at + 6 + (u32)(g - first) * 2) : 0;
    }
    int lo = 0, hi = (int)r16(f, at + 2) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (format == 1) {
            int k = (int)r16(f, at + 4 + (u32)mid * 2);
            if (k == g) return mid;
            if (k < g) lo = mid + 1; else hi = mid - 1;
        } else {
            u32 r = at + 4 + (u32)mid * 6;
            if (g > (int)r16(f, r + 2)) lo = mid + 1;
            else if (g < (int)r16(f, r)) hi = mid - 1;
            else return (int)r16(f, r + 4) + (classes ? 0 : g - (int)r16(f, r));
        }
    }
    return none;
}

int font_cover(const Font *f, u32 at, int g) { return find(f, at, g, false); }

static u32 bytes_of(u32 format) { u32 n = 0; for (; format; format &= format - 1) n += 2; return n; }

/* False: that pair is not here, and the next subtable is asked. */
static bool pair(const Font *f, u32 at, int a, int b, int *out)
{
    int k = find(f, at + r16(f, at + 2), a, false);
    u32 v1 = r16(f, at + 4), size = bytes_of(v1), all = size + bytes_of(r16(f, at + 6)), rec = 0;
    if (k < 0) return false;
    if (r16(f, at) == 1) {
        if (k >= (int)r16(f, at + 8)) return false;
        u32 set = at + r16(f, at + 10 + (u32)k * 2);
        int lo = 0, hi = (int)r16(f, set) - 1;
        while (lo <= hi && !rec) {
            int mid = (lo + hi) / 2;
            u32 r = set + 2 + (u32)mid * (2 + all);
            int second = (int)r16(f, r);
            if (second == b) rec = r + 2;
            else if (second < b) lo = mid + 1;
            else hi = mid - 1;
        }
        if (!rec) return false;
    } else {
        int c1 = find(f, at + r16(f, at + 8), a, true), c2 = find(f, at + r16(f, at + 10), b, true), n2 = (int)r16(f, at + 14);
        if (c1 >= (int)r16(f, at + 12) || c2 >= n2) return false;
        rec = at + 16 + (u32)(c1 * n2 + c2) * all;
    }
    *out = v1 & 4 ? s16(f, rec + bytes_of(v1 & 3)) : 0;
    return true;
}

int kern_pair(const Font *f, int a, int b)
{
    int sum = 0, v;
    for (int i = 0; i < f->npairs; i++) {
        u32 look = f->pairs[i], n = r16(f, look + 4);
        bool far_ = r16(f, look) == 9;
        for (u32 k = 0; k < n; k++) {
            u32 at = look + r16(f, look + 6 + k * 2);
            if (far_) {
                if (r16(f, at + 2) != 2) break;
                at += r32(f, at + 4);
            }
            if (pair(f, at, a, b, &v)) { sum += v; break; }
        }
    }
    return sum;
}

static bool is(const Font *f, u32 at, const char *tag) { return at + 4 <= f->n && !memcmp(f->d + at, tag, 4); }

void kern_open(Font *f, u32 at)
{
    u32 scripts = at + r16(f, at + 4), features = at + r16(f, at + 6), looks = at + r16(f, at + 8), script = 0;
    int n = (int)r16(f, scripts);
    for (int i = 0; i < n; i++) {
        u32 s = scripts + 2 + (u32)i * 6;
        if (!script || is(f, s, "latn") || (is(f, s, "DFLT") && !is(f, script, "latn"))) script = s;
    }
    if (!script) return;
    u32 base = scripts + r16(f, script + 4), lang = r16(f, base) ? base + r16(f, base) : base + r16(f, base + 8);
    for (int i = 0, m = (int)r16(f, lang + 4); i < m; i++) {
        u32 which = r16(f, lang + 6 + (u32)i * 2), rec = features + 2 + which * 6;
        if (which >= r16(f, features) || !is(f, rec, "kern")) continue;
        u32 feature = features + r16(f, rec + 4);
        for (int k = 0, all = (int)r16(f, feature + 2); k < all && f->npairs < COUNT(f->pairs); k++) {
            u32 l = r16(f, feature + 4 + (u32)k * 2);
            if (l >= r16(f, looks)) continue;
            l = looks + r16(f, looks + 2 + l * 2);
            if (r16(f, l) == 2 || r16(f, l) == 9) f->pairs[f->npairs++] = l;
        }
    }
}
