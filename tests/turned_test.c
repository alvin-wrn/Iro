/* What is drawn turned: by quarters it is the same picture, pixel by pixel; at any angle nothing is
   missing between two pieces, and it takes up what it has to. */
#include "platform/clock.h"
#include "render/cpu/cpu.h"
#include "test.h"

#define N 200
static u32 out[N * N], tex[64 * 64];

static Cmd piece(CmdKind kind, float x, float y, float w, float h, float degrees, u32 t)
{
    Cmd c = { .r = { 0, 0, N, N }, .clip = { 0, 0, N, N }, .uv = { x, y, w, h }, .kind = kind, .tex = t, .part = { 1, 1 } };
    int q = (int)(degrees / 90);
    bool whole = degrees == (float)q * 90;
    c.radius = whole ? q == 0 ? 1 : q == 2 ? -1 : 0 : cosf(degrees * IRO_PI / 180);
    c.b = whole ? q == 1 ? 1 : q == 3 ? -1 : 0 : sinf(degrees * IRO_PI / 180);
    return c;
}

static void show(const Cmd *c, int n)
{
    memset(out, 0, sizeof out);
    CmdList l = { c, n };
    cpu_draw(out, N, (IRect){ 0, 0, N, N }, &l, 1);
}

int main(void)
{
    for (int i = 0; i < 64 * 64; i++) tex[i] = 0xFF000000u | (u32)i * 2654435761u >> 8;
    u32 t = texture_new();
    texture_set(t, 64, 64, 1, tex);
    for (int q = 0; q < 4; q++) for (int hard = 0; hard < 2; hard++) {
        Cmd c = piece(CMD_TURNED_IMAGE, 100, 100, 64, 64, (float)q * 90, t);
        c.a = (float)hard;
        show(&c, 1);
        int wrong = 0, seen = 0;
        for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
            int sx = q == 0 ? x : q == 1 ? -1 - y : q == 2 ? -1 - x : y, sy = q == 0 ? y : q == 1 ? x : q == 2 ? -1 - y : -1 - x;
            wrong += out[(100 + sy) * N + 100 + sx] != tex[y * 64 + x];
        }
        for (int i = 0; i < N * N; i++) seen += out[i] != 0;
        CHECK(!wrong && seen == 64 * 64);
    }
    /* four pieces of one colour, next to each other: no hole, at any angle */
    for (int i = 0; i < 64 * 64; i++) tex[i] = 0xFF4080C0u;
    texture_set(t, 64, 64, 1, tex);
    for (int a = 1; a < 360; a += 7) {
        Cmd c[4];
        for (int i = 0; i < 4; i++) {
            Cmd p = piece(CMD_TURNED_IMAGE, 0, 0, 40.3f, 40.3f, (float)a, t);
            float dx = i & 1 ? 0 : -40.3f, dy = i & 2 ? 0 : -40.3f;
            p.uv.x0 = 100.2f + dx * p.radius - dy * p.b;
            p.uv.y0 = 99.7f + dx * p.b + dy * p.radius;
            p.color[0] = (i & 1 ? 4u : 1u) | (i & 2 ? 8u : 2u);
            c[i] = p;
        }
        show(c, 4);
        int holes = 0;
        double area = 0;
        for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
            area += out[y * N + x] >> 24;
            holes += hypotf((float)x - 100, (float)y - 100) < 38 && out[y * N + x] != 0xFF4080C0u;
        }
        CHECK(!holes && fabs(area / 255 - 80.6 * 80.6) < 12);
        Cmd f = c[0];
        f.kind = CMD_TURNED_FILL;
        f.color[0] = 0xFFFFFFFFu;
        show(&f, 1);
        area = 0;
        for (int i = 0; i < N * N; i++) area += out[i] >> 24;
        CHECK(fabs(area / 255 - 40.3 * 40.3) < 8);
    }
    /* how long a big window takes, in a single thread */
    enum { W = 2560, H = 1440 };
    u32 *big = mem_alloc((size_t)W * H * sizeof *big), *px = mem_alloc((size_t)256 * 256 * 4 * sizeof *px);
    for (int i = 0; i < 256 * 256 * 2; i++) px[i] = 0xFF000000u | (u32)i * 77;
    texture_set(t, 256, 256, 8, px);
    for (int a = 0; a < 46; a += 45) {
        static Cmd c[400];
        int n = 0;
        for (int i = 0; i < 400; i++) {
            Cmd p = piece(CMD_TURNED_IMAGE, 0, 0, 170, 170, (float)a, t);
            float dx = (float)(i % 20 - 10) * 170, dy = (float)(i / 20 - 10) * 170;
            p.uv.x0 = W / 2 + dx * p.radius - dy * p.b;
            p.uv.y0 = H / 2 + dx * p.b + dy * p.radius;
            p.r = (Rect){ p.uv.x0 - 242, p.uv.y0 - 242, p.uv.x0 + 242, p.uv.y0 + 242 };
            p.clip = (Rect){ 0, 0, W, H };
            c[n++] = p;
        }
        CmdList l = { c, n };
        double t0 = clock_now();
        cpu_draw(big, W, (IRect){ 0, 0, W, H }, &l, 1);
        printf("turned   %d x %d at %d degrees: %.0f ms in one thread\n", W, H, a, (clock_now() - t0) * 1000);
    }
    mem_free(big);
    mem_free(px);
    texture_free(t);
    return REPORT("turned");
}
