/* The colours that go with one, and the names of those of a palette. */
#include "color/harmony.h"
#include "panels/swatches.h"
#include "test.h"
#include "tools/color.h"

int main(void)
{
    float t[HARMONY_MOST];
    const u32 red = 0xFFFF0000u;
    CHECK(harmony_color(HARMONY_COMPLEMENT, red, 0, 1, 2) == 0xFF00FFFFu);
    CHECK(harmony_color(HARMONY_TRIAD, red, 0, 1, 2) == 0xFF00FF00u && harmony_color(HARMONY_TRIAD, red, 0, 2, 2) == 0xFF0000FFu);
    CHECK(harmony_color(HARMONY_ANALOGOUS, red, 0, 0, 2) == 0xFFFF00FFu && harmony_color(HARMONY_ANALOGOUS, red, 0, 4, 2) == 0xFFFFFF00u);
    for (int h = 0; h < HARMONIES; h++) {
        int n = harmony_turns((Harmony)h, t), own = 0;
        CHECK(n >= 2 && n <= HARMONY_MOST);
        for (u32 k = 0; k < 3000; k++) {
            u32 rgb = 0xFF000000u | (k * 2654435761u >> 8);
            float hue = rgb_to_hsv(rgb, (Hsv){ 0 }).h;
            for (int i = 0; i < n; i++) {
                if (harmony_is_own((Harmony)h, i)) { own++; if (harmony_color((Harmony)h, rgb, hue, i, HARMONY_TONES / 2) != rgb) { CHECK(!"the colour itself is there"); k = 3000; break; } }
                int before = 1000;              /* and each tone is darker than the one before */
                for (int tone = 0; tone < HARMONY_TONES; tone++) {
                    u32 c = harmony_color((Harmony)h, rgb, hue, i, tone);
                    int sum = (int)((c >> 16 & 255) + (c >> 8 & 255) + (c & 255));
                    if (sum > before) { CHECK(!"darker"); k = 3000; }
                    before = sum;
                }
            }
        }
        CHECK(own == 3000);
    }
    CHECK(harmony_color(HARMONY_TRIAD, 0xFF808080u, .3f, 1, 2) == 0xFF808080u);        /* greys go with themselves */

    char p[64];
    CHECK(palette_part("marca_12", p, sizeof p) == 12 && !strcmp(p, "marca"));
    CHECK(palette_part("a_b_3", p, sizeof p) == 3 && !strcmp(p, "a_b"));
    CHECK(palette_part("side", p, sizeof p) == 0 && !strcmp(p, "side"));
    CHECK(palette_part("tone5", p, sizeof p) == 0 && !strcmp(p, "tone5") && palette_part("_1", p, sizeof p) == 0);
    return REPORT("harmony");
}
