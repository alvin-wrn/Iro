/* Letters that are drawn in another way in a column: the "vert" of the GSUB table. */
#include "gfx/font_data.h"

void stand_open(Font *f, u32 at)
{
    u32 features = at + r16(f, at + 6), looks = at + r16(f, at + 8);
    int n = (int)r16(f, features);
    for (int pass = 0; pass < 2 && !f->nstand; pass++) for (int i = 0; i < n; i++) {        /* whatever the script: they are the same */
        u32 rec = features + 2 + (u32)i * 6;
        if (rec + 6 > f->n || memcmp(f->d + rec, pass ? "vrt2" : "vert", 4)) continue;
        u32 feature = features + r16(f, rec + 4);
        for (int k = 0, all = (int)r16(f, feature + 2); k < all && f->nstand < COUNT(f->stand); k++) {
            u32 l = r16(f, feature + 4 + (u32)k * 2);
            if (l >= r16(f, looks)) continue;
            l = looks + r16(f, looks + 2 + l * 2);
            bool known = r16(f, l) != 1 && r16(f, l) != 7;
            for (int q = 0; q < f->nstand; q++) known |= f->stand[q] == l;
            if (!known) f->stand[f->nstand++] = l;
        }
    }
}

int font_standing(const Font *f, int g)
{
    for (int i = 0; i < f->nstand; i++) {
        u32 look = f->stand[i], n = r16(f, look + 4);
        bool far_ = r16(f, look) == 7;
        for (u32 k = 0; k < n; k++) {
            u32 at = look + r16(f, look + 6 + k * 2);
            if (far_) {
                if (r16(f, at + 2) != 1) break;
                at += r32(f, at + 4);
            }
            int c = font_cover(f, at + r16(f, at + 2), g), format = (int)r16(f, at);
            if (c < 0) continue;
            if (format == 1) return (g + s16(f, at + 4)) & 0xFFFF;
            if (format == 2 && c < (int)r16(f, at + 4)) return (int)r16(f, at + 6 + (u32)c * 2);
        }
    }
    return 0;
}
