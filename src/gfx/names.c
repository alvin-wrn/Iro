/* What a font is called, and how heavy it is. */
#include "core/str.h"
#include "gfx/font_data.h"

/* The English one when there are several. */
static bool name(const Font *f, int id, char *out, size_t cap)
{
    u32 at = f->name, best = 0;
    int n = (int)r16(f, at + 2), rank = 0;
    for (int i = 0; i < n; i++) {
        u32 r = at + 6 + (u32)i * 12, platform = r16(f, r), lang = r16(f, r + 4);
        if ((int)r16(f, r + 6) != id) continue;
        int k = platform == 3 ? (lang == 0x409 ? 4 : (lang & 0x3FF) == 9 ? 3 : 2) : platform == 0 ? 2 : platform == 1 && !lang ? 1 : 0;
        if (k > rank) { rank = k; best = r; }
    }
    if (!best) return false;
    u32 len = r16(f, best + 8), from = at + r16(f, at + 4) + r16(f, best + 10);
    char s[512];
    size_t m = 0;
    if (rank == 1) for (u32 i = 0; i < len && m + 4 < sizeof s; i++) { u32 c = r8(f, from + i); m += (size_t)utf8_put(s + m, c < 0x80 ? c : 0xFFFD); }
    else for (u32 i = 0; i + 1 < len && m + 4 < sizeof s; i += 2) {
        u32 c = r16(f, from + i);
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < len) { c = 0x10000 + ((c - 0xD800) << 10) + (r16(f, from + i + 2) - 0xDC00); i += 2; }
        if (c >= 0x20) m += (size_t)utf8_put(s + m, c);
    }
    s[m] = 0;
    str_copy(out, cap, s);
    return out[0] != 0;
}

bool font_names(const Font *f, FontNames *out)
{
    memset(out, 0, sizeof *out);
    if (!f->name) return false;
    if (!name(f, 16, out->family, sizeof out->family) && !name(f, 1, out->family, sizeof out->family)) return false;
    if (!name(f, 17, out->style, sizeof out->style) && !name(f, 2, out->style, sizeof out->style)) str_copy(out->style, sizeof out->style, "Regular");
    out->weight = f->os2 ? (int)r16(f, f->os2 + 4) : 400;
    out->italic = f->os2 && (r16(f, f->os2 + 62) & 0x201);
    return true;
}
