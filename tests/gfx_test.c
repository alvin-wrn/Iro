#include "gfx/svg.h"
#include "platform/fs.h"
#include "test.h"

static u8 px[64 * 64];
static const Mask m = { px, 64, 64, 64 };

static bool draw(const char *svg, u32 *color)
{
    memset(px, 0, sizeof px);
    return svg_mask(svg, strlen(svg), m, color);
}

static double covered(void)     /* in pixels */
{
    double t = 0;
    for (int i = 0; i < 64 * 64; i++) t += px[i] / 255.0;
    return t;
}

static bool near_to(double a, double b, double by) { return fabs(a - b) <= by; }

int main(void)
{
    u32 c = 0;
    CHECK(draw("<svg viewBox=\"0 0 64 64\"><rect x=\"8\" y=\"8\" width=\"16\" height=\"32\" fill=\"#d9c6b0\"/></svg>", &c));
    CHECK(near_to(covered(), 512, 2));
    CHECK((c & 0xFFFFFF) == 0xD9C6B0);
    CHECK(px[20 * 64 + 12] == 255 && px[20 * 64 + 40] == 0);
    CHECK(draw("<svg viewBox=\"0 0 64 64\"><circle cx=\"32\" cy=\"32\" r=\"20\"/></svg>", NULL));
    CHECK(near_to(covered(), 1256.6, 12));      /* the curve is cut a tenth of a pixel off at most */
    CHECK(draw("<svg viewBox=\"0 0 64 64\"><path d=\"M8 32H56\" fill=\"none\" stroke=\"#000\" stroke-width=\"4\"/></svg>", NULL));
    CHECK(near_to(covered(), 48 * 4, 14));      /* and its two ends */
    /* a hole: the inner outline runs the other way */
    CHECK(draw("<svg viewBox=\"0 0 64 64\"><path d=\"M0 0H64V64H0ZM16 16V48H48V16Z\"/></svg>", NULL));
    CHECK(near_to(covered(), 4096 - 1024, 2));
    CHECK(!draw("this is not a picture", NULL));

    size_t n;
    char *logo = fs_read("assets/iro.svg", &n);
    CHECK(logo != NULL);
    memset(px, 0, sizeof px);
    CHECK(logo && svg_mask(logo, n, m, &c));
    CHECK((c & 0xFFFFFF) == 0xD9C6B0);
    CHECK(covered() > 200 && covered() < 3000);
    mem_free(logo);

    /* every icon draws something */
    FsList l = { 0 };
    fs_list("assets/icons", &l);
    CHECK(l.n >= 41);
    for (int i = 0; i < l.n; i++) {
        char p[300];
        snprintf(p, sizeof p, "assets/icons/%s", l.v[i].name);
        char *t = fs_read(p, &n);
        memset(px, 0, sizeof px);
        bool ok = t && svg_mask(t, n, m, NULL) && covered() > 20;
        if (!ok) printf("%s\n", p);
        CHECK(ok);
        mem_free(t);
    }
    return REPORT("gfx");
}

