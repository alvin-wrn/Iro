/* Pictures whose weight, lines and harmony are known beforehand. */
#include "analysis/study.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "test.h"

#define W 480
#define H 320
static u32 px[W * H];
static void nothing(void) { }

static void fill(u32 c) { for (int i = 0; i < W * H; i++) px[i] = c; }
static void box(int x0, int y0, int x1, int y1, u32 c) { for (int y = imax(0, y0); y < imin(H, y1); y++) for (int x = imax(0, x0); x < imin(W, x1); x++) px[y * W + x] = c; }

/* With soft edges, as a brush does. */
static void line(double x0, double y0, double x1, double y1, double wide, u32 c)
{
    double dx = x1 - x0, dy = y1 - y0, n = dx * dx + dy * dy;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        double t = fmin(1, fmax(0, ((x - x0) * dx + (y - y0) * dy) / n)), d = hypot(x - x0 - t * dx, y - y0 - t * dy), k = fmin(1, fmax(0, wide / 2 + .5 - d));
        u32 *p = &px[y * W + x], out = 0xFF;
        for (int sh = 16; sh >= 0; sh -= 8) out = out << 8 | (u32)((*p >> sh & 255) * (1 - k) + (c >> sh & 255) * k + .5);
        if (k > 0) *p = out;
    }
}

static Study *study(void)
{
    Look *l = look_of(px, W, H);
    Study *s = study_of(l);
    look_free(l);
    return s;
}

static bool near_(double a, double b, double by) { return fabs(a - b) <= by; }

static void spaces(void)
{
    static const u32 c[] = { 0xFF000000, 0xFFFFFFFF, 0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFFD9C6B0, 0xFF123456 };
    for (int i = 0; i < COUNT(c); i++) {
        float lab[3];
        oklab_of(c[i], lab);
        u32 b = oklab_rgb(lab);
        for (int sh = 0; sh < 24; sh += 8) CHECK(abs((int)(b >> sh & 255) - (int)(c[i] >> sh & 255)) <= 1);
    }
    float red[3];
    oklab_of(0xFF0000, red);
    CHECK(near_(red[0], .628, .001) && near_(red[1], .2249, .001) && near_(red[2], .1258, .001));
}

static void weights(void)
{
    fill(0xFFFFFFFF);
    Study *s = study();
    CHECK(!s->weight.any && s->weight.lean_x == 0 && !s->lines.v.n && !s->lines.meet && !s->colors.hues);
    study_free(s);

    box(40, 120, 120, 200, 0xFF000000);                 /* alone at the left: it is there */
    s = study();
    CHECK(s->weight.any && near_(s->weight.x, 80. / W, .01) && near_(s->weight.y, .5, .01));
    CHECK(s->weight.left > .99 && s->weight.lean_x < -.6 && near_(s->weight.lean_y, 0, .02));
    study_free(s);

    box(360, 120, 440, 200, 0xFF000000);                /* and its double at the other side */
    s = study();
    CHECK(near_(s->weight.lean_x, 0, .01) && near_(s->weight.left, .5, .01));
    study_free(s);

    fill(0xFFFFFFFF);                                   /* a black one weighs more than a light grey one, and red more than grey */
    box(40, 120, 120, 200, 0xFF000000);
    box(360, 120, 440, 200, 0xFFD0D0D0);
    s = study();
    CHECK(s->weight.left > .7);
    study_free(s);
    fill(0xFF808080);
    box(40, 120, 120, 200, 0xFFD03020);
    box(360, 120, 440, 200, 0xFF6A6A6A);
    s = study();
    CHECK(s->weight.left > .7);
    study_free(s);

    fill(0);                                            /* on nothing at all */
    box(40, 20, 120, 100, 0xFF999999);
    s = study();
    CHECK(s->weight.any && s->weight.left > .99 && s->weight.top > .99);
    CHECK(s->colors.n == 1 && near_(s->colors.tone[0].area, 1, 1e-6) && s->colors.of[0] == TONES);
    study_free(s);
}

static void lines(void)
{
    static const double turn[] = { 0, 30, 60, 90, 120, 150 };
    for (int i = 0; i < COUNT(turn); i++) {
        double a = turn[i] * 3.14159265358979 / 180, dx = 100 * cos(a), dy = 100 * sin(a);
        fill(0xFFFFFFFF);
        for (int k = -2; k <= 2; k++) line(240 - dx - k * 40 * sin(a), 160 - dy + k * 40 * cos(a), 240 + dx - k * 40 * sin(a), 160 + dy + k * 40 * cos(a), 5, 0xFF000000);
        Study *s = study();
        CHECK(s->lines.mains >= 1 && near_(remainder(s->lines.main[0].angle - turn[i], 180), 0, 1.5) && s->lines.main[0].part > .85);
        CHECK(s->lines.order > .8 && !s->lines.meet);
        CHECK(s->lines.way[turn[i] == 0 ? FLOW_CALM : turn[i] == 90 ? FLOW_FIRM : FLOW_DYNAMIC] > .85);
        CHECK(s->lines.v.n >= 5 && s->lines.v.n <= 9);          /* each one once, and not its two sides */
        study_free(s);
    }

    fill(0xFFF0F0F0);                                   /* they all go to one place, inside; and then to one outside */
    for (int i = 0; i < 9; i++) { double a = i * .7 + .2; line(300 + 60 * cos(a), 140 + 60 * sin(a), 300 + 150 * cos(a), 140 + 150 * sin(a), 4, 0xFF203040); }
    Study *s = study();
    CHECK(s->lines.meet && near_(s->lines.x, 300. / W, .02) && near_(s->lines.y, 140. / H, .02) && s->lines.part > .7);
    CHECK(s->lines.order < .4);
    study_free(s);
    fill(0xFFF0F0F0);
    for (int i = 0; i < 7; i++) line(20, 20 + i * 45, 300, 160 + (20 + i * 45 - 160) * 340. / 620, 4, 0xFF203040);
    s = study();
    CHECK(s->lines.meet && near_(s->lines.x, 640. / W, .1) && near_(s->lines.y, .5, .05));
    study_free(s);

    fill(0xFFFFFFFF);                                   /* a box has corners, and no place it goes to */
    box(100, 80, 380, 240, 0xFF000000);
    s = study();
    CHECK(!s->lines.meet && s->lines.v.n == 4 && near_(s->lines.way[FLOW_CALM], 280. / 440, .03) && near_(s->lines.way[FLOW_FIRM], 160. / 440, .03));
    study_free(s);

    fill(0xFFFFFFFF);                                   /* one that is broken goes two ways */
    line(40, 250, 240, 220, 30, 0xFF000000);
    line(240, 220, 440, 90, 30, 0xFF000000);
    s = study();
    CHECK(s->lines.mains >= 2);
    double a0 = s->lines.main[0].angle, a1 = s->lines.main[1].angle;
    CHECK(near_(fmin(a0, a1), 147, 3) && near_(fmax(a0, a1), 171.5, 3));
    study_free(s);

    fill(0xFFFFFFFF);                                   /* an L is one that stands and one that lies, though one of its sides is shorter */
    box(200, 100, 206, 170, 0xFF000000);
    box(200, 164, 250, 170, 0xFF000000);
    s = study();
    CHECK(s->lines.way[FLOW_FIRM] > .4 && s->lines.way[FLOW_CALM] > .25 && s->lines.way[FLOW_DYNAMIC] < .05);
    study_free(s);

    u32 seed = 7;                                       /* and noise says nothing */
    for (int i = 0; i < W * H; i++) { seed = seed * 1664525u + 1013904223u; px[i] = 0xFF000000u | (seed >> 24) * 0x10101u; }
    s = study();
    CHECK(!s->lines.meet);
    study_free(s);
}

static const Tone *tone_near(const Colors *c, u32 rgb)
{
    const Tone *best = NULL;
    float least = .08f, want[3];
    oklab_of(rgb, want);
    for (int i = 0; i < c->n; i++) {
        const float *l = c->tone[i].lab;
        float d = sqrtf((l[0] - want[0]) * (l[0] - want[0]) + (l[1] - want[1]) * (l[1] - want[1]) + (l[2] - want[2]) * (l[2] - want[2]));
        if (d < least) { least = d; best = &c->tone[i]; }
    }
    return best;
}

static void colors(void)
{
    fill(0xFFFFFFFF);                                   /* how much of each */
    box(0, 0, 120, 320, 0xFF2050C0);
    box(120, 0, 168, 320, 0xFF101010);
    Study *s = study();
    CHECK(s->colors.n == 3 && near_(s->colors.tone[0].area, .65, .01) && near_(s->colors.tone[1].area, .25, .01) && near_(s->colors.tone[2].area, .1, .01));
    CHECK(s->colors.tone[0].role == ROLE_NEUTRAL && s->colors.tone[1].role != ROLE_STRAY && s->colors.harmony == HARMONY_ONE);
    CHECK(s->colors.warm < .01 && s->colors.dark < .3 && s->colors.light > .95);
    study_free(s);

    fill(0xFF1D2B5C);                                   /* blues, and a green that calls for itself */
    box(0, 0, 480, 120, 0xFF3A5BB8);
    box(0, 120, 200, 200, 0xFF8FA6E0);
    s = study();
    CHECK(s->colors.inside > .99 && s->colors.fit > .9);
    study_free(s);
    box(380, 220, 460, 300, 0xFF30D030);
    s = study();
    const Tone *t = tone_near(&s->colors, 0xFF30D030);
    CHECK(t && t->fits < 2 && (t->role == ROLE_STRAY || t->role == ROLE_CONTRAST) && t->pull > 1.5 * t->area && t->better != t->rgb);
    CHECK(s->colors.tone[0].role == ROLE_FITS && s->colors.inside < .95);
    if (t) {                                            /* and what is offered instead does fit */
        Tone b = *t;
        oklab_of(b.better, b.lab);
        CHECK(near_(b.lab[0], t->lab[0], .02));
    }
    study_free(s);

    fill(0xFFFFFFFF);                                   /* what is soft at its edges is still of its colour */
    line(60, 90, 420, 100, 60, 0xFF1D2B5C);
    line(60, 220, 420, 210, 60, 0xFF3A5BB8);
    for (int y = -30; y <= 30; y++) for (int x = -30; x <= 30; x++) {
        double k = fmin(1, fmax(0, (30 - hypot(x, y)) / 8));
        u32 *p = &px[(160 + y) * W + 400 + x], v = 0xFF;
        for (int sh = 16; sh >= 0; sh -= 8) v = v << 8 | (u32)((*p >> sh & 255) * (1 - k) + (0x40B040 >> sh & 255) * k + .5);
        *p = v;
    }
    s = study();
    t = tone_near(&s->colors, 0xFF40B040);
    CHECK(s->colors.harmony == HARMONY_ONE);            /* blues and a green are not a triad */
    CHECK(t && abs((int)(t->rgb >> 16 & 255) - 0x40) < 8 && abs((int)(t->rgb >> 8 & 255) - 0xB0) < 8 && abs((int)(t->rgb & 255) - 0x40) < 8);
    study_free(s);

    fill(0xFFD04030);                                   /* three that are far from each other, and as many of each, are a triad; two are not */
    box(160, 0, 320, 320, 0xFF30A040);
    box(320, 0, 480, 320, 0xFF3050D0);
    s = study();
    CHECK(s->colors.harmony == HARMONY_TRIAD && s->colors.inside > .99);
    study_free(s);
    fill(0xFFD04030);
    box(240, 0, 480, 320, 0xFF20B0B0);
    s = study();
    CHECK(s->colors.harmony == HARMONY_COMPLEMENT);
    study_free(s);

    fill(0xFF1D2B5C);                                   /* the same blues with a bit of orange: an accent, one way or another */
    box(0, 0, 480, 120, 0xFF3A5BB8);
    box(400, 240, 440, 280, 0xFFF08A20);
    s = study();
    t = tone_near(&s->colors, 0xFFF08A20);
    CHECK(t && (t->role == ROLE_ACCENT || t->role == ROLE_CONTRAST));
    study_free(s);
}

int main(void)
{
    jobs_start(nothing);
    spaces();
    weights();
    lines();
    colors();
    double t = clock_now(), least = 1e9;
    fill(0xFFF0F0F0);
    for (int i = 0; i < 60; i++) line(i * 37 % W, i * 53 % H, i * 91 % W, i * 29 % H, 3, 0xFF000000u | (u32)i * 0x3A7F1Du);
    for (int i = 0; i < 8; i++) { t = clock_now(); study_free(study()); least = fmin(least, clock_now() - t); }
    printf("a busy one takes %.1f ms\n", least * 1000);
    jobs_stop();
    return REPORT("analysis");
}
