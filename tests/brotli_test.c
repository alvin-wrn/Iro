/* What Brotli's own program compressed, read again. Without files, damage only. */
#include "core/brotli.h"
#include "platform/clock.h"
#include "platform/fs.h"
#include "platform/resource.h"
#include "test.h"

int main(int argc, char **argv)
{
    size_t wn, n, m, k;
    const u8 *words = (const u8 *)resource_get("BROTLI_WORDS", &wn);
    CHECK(words && wn == 122784);
    if (!words) return REPORT("brotli");
    /* "Iro " many times, as Brotli leaves it, and a piece kept as it was */
    static const u8 raw[] = { 0x0B, 0x01, 0x80, 'I', 'r', 'o', 0x03 };
    u8 *o = brotli_read(raw, sizeof raw, 100, words, &m);
    CHECK(o && m == 3 && !memcmp(o, "Iro", 3));
    mem_free(o);
    for (int i = 1; i + 1 < argc; i += 2) {
        u8 *a = (u8 *)fs_read(argv[i], &n), *b = (u8 *)fs_read(argv[i + 1], &k);
        double t = clock_now();
        o = brotli_read(a, n, k + 10, words, &m);
        t = clock_now() - t;
        size_t same = 0;
        while (o && same < m && same < k && o[same] == b[same]) same++;
        bool ok = o && m == k && same == k;
        CHECK(ok);
        if (!ok) printf("%s: %d of %d, equal %d\n", argv[i], o ? (int)m : -1, (int)k, (int)same);
        else if (k > 1000000) printf("%.0f MB/s\n", (double)k / t / 1e6);
        mem_free(o);
        u32 r = 5;
        for (int q = 0; q < 60 && n > 4 && n < 200000; q++) {
            for (int j = 0; j < 3; j++) { r = r * 1664525 + 1013904223; a[(r >> 8) % n] ^= (u8)(r >> 24); }
            mem_free(brotli_read(a, n - (size_t)(q & 1), k + 10, words, &m));
        }
        mem_free(a);
        mem_free(b);
    }
    return REPORT("brotli");
}
