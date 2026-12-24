#include "color/icc.h"
#include "color/modes.h"
#include "core/deflate.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "test.h"

static void nothing(void) { }

static double apart(u32 a, u32 b)
{
    double l[2][3], d = 0;
    for (int i = 0; i < 2; i++) {
        u32 c = i ? b : a;
        double rgb[3] = { srgb_to_linear((u8)(c >> 16)), srgb_to_linear((u8)(c >> 8)), srgb_to_linear((u8)c) }, x[3];
        linear_srgb_to_xyz(rgb, x);
        xyz_to_lab(x, l[i]);
    }
    for (int i = 0; i < 3; i++) d += (l[0][i] - l[1][i]) * (l[0][i] - l[1][i]);
    return sqrt(d);
}

static void streams(void)
{
    enum { N = 300000 };
    u8 *a = mem_alloc(N), *b = mem_alloc(N);
    u32 seed = 1;
    for (int kind = 0; kind < 4; kind++) {
        for (int i = 0; i < N; i++) {
            seed = seed * 1664525 + 1013904223;
            a[i] = (u8)(kind == 0 ? 0 : kind == 1 ? seed >> 24 : kind == 2 ? i / 7 % 90 + (seed >> 30) : (u8)"the quick brown fox "[(i + i / 900) % 20]);
        }
        StrBuf s = { 0 };
        deflate_piece(&s, a, 100001, false);        /* three pieces, as from three threads */
        deflate_piece(&s, a + 100001, 0, false);
        deflate_piece(&s, a + 100001, N - 100001, true);
        memset(b, 0xAA, N);
        CHECK(inflate_exact(b, N, s.s, s.n) && !memcmp(a, b, N));
        CHECK(!inflate_exact(b, N - 1, s.s, s.n) && !inflate_exact(b, N, s.s, s.n / 2));
        if (kind == 0) CHECK(s.n < 2000);
        if (kind == 3) CHECK(s.n < N / 20);
        if (kind == 1) CHECK(s.n < N + N / 100);
        for (int i = 0; i < 300; i++) {             /* broken ones must not hang nor write out of place */
            seed = seed * 1664525 + 1013904223;
            s.s[seed % s.n] ^= (char)(1 << (seed >> 29));
            inflate_exact(b, N, s.s, s.n);
        }
        sb_free(&s);
    }
    CHECK(crc32_add(0, "123456789", 9) == 0xCBF43926);
    CHECK(adler32("Wikipedia", 9) == 0x11E60398);
    CHECK(adler32_join(adler32("Wiki", 4), adler32("pedia", 5), 5) == 0x11E60398);
    mem_free(a);
    mem_free(b);
}

static void inks(void)
{
    static const u32 easy[] = { 0xFFFFFF, 0x808080, 0x404040, 0xD9C6B0, 0xA05040, 0x406080, 0x90A070, 0xC08090, 0x305030, 0xE0D0A0 };
    for (int p = 0; p < PRINT_COUNT; p++) {
        double t = clock_now();
        print_prepare((Print)p);
        printf("color    the table of %s: %.0f ms\n", print_ids[p], (clock_now() - t) * 1000);
        double worst = 0;
        for (int i = 0; i < COUNT(easy); i++) worst = fmax(worst, apart(easy[i], print_proof((Print)p, easy[i])));
        CHECK(worst < 4);                           /* what fits in the inks comes back as it was */
        u8 k[4];
        print_from_rgb((Print)p, 0xFFFFFF, k);
        CHECK(!k[0] && !k[1] && !k[2] && !k[3]);
        print_from_rgb((Print)p, 0, k);
        CHECK(k[3] > 230 && k[0] + k[1] + k[2] + k[3] <= print_most_ink((Print)p) * 255 + 3);
        print_from_rgb((Print)p, 0x00FF00, k);
        CHECK(k[0] > 100 && k[2] > 180 && k[1] < 60);
        CHECK(apart(0x00FF00, print_proof((Print)p, 0x00FF00)) > 20);       /* and what does not is seen not to */
        /* neighbours stay neighbours: no jumps along the greys */
        double jump = 0;
        for (int g = 1; g < 256; g++) jump = fmax(jump, apart(print_proof((Print)p, (u32)(g - 1) * 0x10101u), print_proof((Print)p, (u32)g * 0x10101u)));
        CHECK(jump < 2.5);
    }
}

static u32 be(const char *s) { const u8 *p = (const u8 *)s; return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

static void profile(void (*make)(StrBuf *), const char *space)
{
    StrBuf b = { 0 };
    make(&b);
    CHECK(be(b.s) == b.n && !memcmp(b.s + 36, "acsp", 4) && !memcmp(b.s + 16, space, 4));
    u32 n = be(b.s + 128);
    bool ok = n > 3 && n < 20;
    for (u32 i = 0; i < n && ok; i++) ok = !(be(b.s + 136 + 12 * i) & 3) && (u64)be(b.s + 136 + 12 * i) + be(b.s + 140 + 12 * i) <= b.n;
    CHECK(ok);
    sb_free(&b);
}
static void p3(StrBuf *b) { icc_rgb(b, RGB_P3); }
static void coated(StrBuf *b) { icc_print(b, PRINT_COATED); }

int main(void)
{
    jobs_start(nothing);
    streams();
    inks();
    profile(p3, "RGB ");
    profile(icc_grey, "GRAY");
    profile(coated, "CMYK");

    u32 px[3] = { 0xFFFF0000, 0x80FFFFFF, 0xFF000000 };
    rgb_convert(px, 3, RGB_P3);
    CHECK(px[0] == 0xFFEA3323 && px[1] == 0x80FFFFFF && px[2] == 0xFF000000);       /* the well known red of sRGB in P3 */
    for (int i = 0; i < 256; i++) if (linear_to_srgb(srgb_to_linear((u8)i)) != i) CHECK(!"the curve does not come back");
    CHECK(color_grey(0xFFFFFF) == 255 && color_grey(0) == 0 && color_grey(0x808080) == 0x80);
    CHECK(color_mode_one(0xFFC0C0C0, CM_BITMAP, 0) == 0xFFFFFFFF && color_mode_one(0xFF202020, CM_BITMAP, 0) == 0xFF000000);
    float hsl[3];
    for (u32 c = 0; c < 0xFFFFFF; c += 70001) { rgb_to_hsl(c, hsl, 0); if ((hsl_to_rgb(hsl) & 0xFFFFFF) != c) CHECK(!"HSL does not come back"); }
    jobs_stop();
    return REPORT("color");
}
