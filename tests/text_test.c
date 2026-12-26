/* Where letters go: columns, curves, outlines, boxes that are filled, and other fonts. */
#include "doc/shape.h"
#include "media/fonts.h"
#include "media/typeset.h"
#include "platform/win.h"
#include "test.h"

static const Font *f[3];
static const double none = 1e-6;

static Origin text(const char *s) { return (Origin){ .kind = ORIGIN_TEXT, .size = 40, .text = (char *)s, .m = { 1, 0, 0, 0, 1, 0 } }; }

/* Its corners in the plane of the text, by its outline. */
static bool letter_box(const Letter *l, double b[4])
{
    Path p = { 0 };
    float is[4];
    double k = 1. / font_units(f[l->font]);
    path_reset(&p, 5);
    bool some = font_outline(f[l->font], l->glyph, &p, is) && p.pt.n;
    b[0] = b[1] = 1e300; b[2] = b[3] = -1e300;
    for (int i = 0; i < p.pt.n; i++) {
        double x, y;
        letter_place(l, p.pt.v[i].x * k, -p.pt.v[i].y * k, &x, &y);
        b[0] = fmin(b[0], x); b[1] = fmin(b[1], y); b[2] = fmax(b[2], x); b[3] = fmax(b[3], y);
    }
    path_free(&p);
    return some;
}

static void all_box(const Typeset *t, double b[4])
{
    double one[4];
    b[0] = b[1] = 1e300; b[2] = b[3] = -1e300;
    for (int i = 0; i < t->letter.n; i++) if (letter_box(&t->letter.v[i], one)) for (int k = 0; k < 4; k++) b[k] = k < 2 ? fmin(b[k], one[k]) : fmax(b[k], one[k]);
}

/* Each place between letters is found where it is seen. */
static bool found(const Typeset *t, const char *s)
{
    int wrong = 0;
    for (int i = 0; i <= t->n; i++) {
        const Line *l = &t->line.v[typeset_line(t, i)];
        double x, y, u, v;
        if (((u8)s[i] & 0xC0) == 0x80) continue;
        typeset_to(t, t->caret[i], l->y - l->up * .3, &x, &y);
        typeset_from(t, x, y, &u, &v);
        int at = typeset_at(t, u, v);
        wrong += at != i && fabs(t->caret[at] - t->caret[i]) > .5;
    }
    return !wrong;
}

static void columns(void)
{
    static const char s[] = "\xE7\xB8\xA6\xE6\x9B\xB8\xE3\x80\x8C\xE3\x81\x8D\xE3\x80\x8D\nabc";      /* two of the east, one in brackets; and Latin */
    Origin o = text(s);
    Typeset t;
    double a[4], b[4], c[4];
    o.flow = FLOW_DOWN;
    typeset(f, 3, &o, &t);
    CHECK(t.columns && t.line.n == 2 && t.letter.n == 8 && found(&t, s));
    CHECK(letter_box(&t.letter.v[0], a) && letter_box(&t.letter.v[1], b) && letter_box(&t.letter.v[5], c));
    CHECK(b[1] > a[1] && fabs((a[0] + a[2]) / 2 - (b[0] + b[2]) / 2) < 4 && c[2] < a[0]);         /* downwards, and the next column at the left */
    CHECK(fabs(t.letter.v[0].s) < none && fabs(t.letter.v[0].c - 1) < none && fabs(t.letter.v[5].s - 1) < none);       /* one stands, the other lies */
    CHECK(t.letter.v[0].font && t.letter.v[5].font == 0);
    typeset_free(&t);
    o.rightward = true;
    typeset(f, 3, &o, &t);
    CHECK(letter_box(&t.letter.v[0], a) && letter_box(&t.letter.v[5], c) && c[0] > a[2] && found(&t, s));
    typeset_free(&t);
    o.flow = FLOW_UPRIGHT;
    typeset(f, 3, &o, &t);
    CHECK(fabs(t.letter.v[5].c - 1) < none && t.letter.v[6].y - t.letter.v[5].y > 39 && found(&t, s));
    typeset_free(&t);
    /* brackets have another shape in a column, or lie */
    int g = font_glyph(f[1], 0x300C), other = font_standing(f[1], g);
    CHECK(other && other != g && !font_standing(f[1], font_glyph(f[1], 0x7E26)));
}

static void curve(void)
{
    static const char s[] = "Around it";
    Origin o = text(s);
    Typeset t;
    o.place = TEXT_ALONG;
    o.rail = shape_ellipse(-200, -200, 200, 200);
    typeset(f, 1, &o, &t);
    CHECK(t.rail && fabs(rail_length(t.rail) - 2 * IRO_PI * 200) < 1.5 && found(&t, s));
    int wrong = 0;
    for (int i = 0; i < t.letter.n; i++) {
        const Letter *l = &t.letter.v[i];
        double x, y, half = font_advance(f[0], l->glyph) * .5 / font_units(f[0]);
        letter_place(l, half, 0, &x, &y);               /* its middle is on the circle, and it stands on it */
        wrong += fabs(hypot(x, y) - 200) > .3 || fabs(l->c * x + l->s * y) > 2 || fabs(l->k - 40) > none;
    }
    CHECK(!wrong);
    double first = t.letter.v[0].x;
    typeset_free(&t);
    o.rise = 30;
    o.slide = 50;
    typeset(f, 1, &o, &t);
    double x, y;
    letter_place(&t.letter.v[0], 0, 0, &x, &y);
    CHECK(fabs(hypot(x, y) - 230) < 3 && fabs(t.letter.v[0].x - first) > 10 && found(&t, s));
    typeset_free(&t);
    o.rise = o.slide = 0;
    o.fill = true;                      /* as big as to go all around */
    typeset(f, 1, &o, &t);
    CHECK(fabs(t.line.v[0].width - rail_length(t.rail)) < .01 && t.letter.v[0].k > 80);
    typeset_free(&t);
    form_free(o.rail);
    o.fill = false;
    o.rail = shape_line(0, 0, 30, 0);   /* too short: it goes on */
    typeset(f, 1, &o, &t);
    CHECK(t.letter.v[t.letter.n - 1].x > 60 && fabs(t.letter.v[t.letter.n - 1].y) < none);
    typeset_free(&t);
    form_free(o.rail);
}

static void boxes(void)
{
    static const char s[] = "One line\nand another one";
    Origin o = text(s);
    Typeset t;
    double y[TEXT_STANDS], last[TEXT_STANDS];
    o.wide = 600;
    o.high = 500;
    for (int i = 0; i < TEXT_STANDS; i++) {
        o.stand = (TextStand)i;
        typeset(f, 1, &o, &t);
        y[i] = t.line.v[0].y - t.up;
        last[i] = t.line.v[t.line.n - 1].y + t.down;
        CHECK(found(&t, s) && t.box[1] >= -none && fabs(t.box[3] - 500) < none);
        typeset_free(&t);
    }
    CHECK(fabs(y[TEXT_TOP]) < none && fabs(last[TEXT_BOTTOM] - 500) < none && fabs(y[TEXT_MIDDLE] - (500 - last[TEXT_MIDDLE])) < none);
    CHECK(fabs(y[TEXT_SPREAD]) < none && fabs(last[TEXT_SPREAD] - 500) < none);
}

static void filling(void)
{
    static const char s[] = "Every line of this grows until there is no more room for it";
    Origin o = text(s);
    Typeset t;
    double b[4], one[4];
    o.fill = true;
    static const double sizes[][2] = { { 600, 600 }, { 1200, 200 }, { 200, 900 } };
    for (int i = 0; i < COUNT(sizes); i++) {
        o.wide = sizes[i][0];
        o.high = sizes[i][1];
        o.stand = TEXT_SPREAD;
        typeset(f, 1, &o, &t);
        all_box(&t, b);
        /* by its ink it touches both sides, and does not go out */
        CHECK(b[0] > -1 && b[2] < o.wide + 1 && b[1] > -1 && b[3] < o.high + 1 && (b[2] - b[0]) * (b[3] - b[1]) > o.wide * o.high * .85);
        CHECK(found(&t, s));
        typeset_free(&t);
    }
    /* only as wide as it is told: what the person wrote is what lines are */
    Origin w = text("A\nlonger");
    w.fill = true;
    w.wide = 300;
    typeset(f, 1, &w, &t);
    CHECK(t.line.n == 2 && t.line.v[0].k > 2 * t.line.v[1].k);
    all_box(&t, b);
    CHECK(fabs(b[0]) < 1 && fabs(b[2] - 300) < 1);
    typeset_free(&t);
    w.text = "";                        /* it can always be written in */
    typeset(f, 1, &w, &t);
    CHECK(t.line.n == 1 && t.n == 0);
    typeset_free(&t);
    /* in a circle: all the ink is inside, and it takes most of it */
    o.wide = o.high = 0;
    o.place = TEXT_INSIDE;
    o.align = TEXT_CENTER;
    o.rail = shape_ellipse(0, 0, 800, 800);
    for (int k = 0; k < 2; k++) {
        o.fill = !k;
        o.stand = TEXT_MIDDLE;
        typeset(f, 1, &o, &t);
        int out = 0;
        double area = 0;
        for (int i = 0; i < t.letter.n; i++) {
            if (!letter_box(&t.letter.v[i], one)) continue;
            area += (one[2] - one[0]) * (one[3] - one[1]);
            for (int q = 0; q < 4; q++) out += hypot(one[q & 1 ? 2 : 0] - 400, one[q & 2 ? 3 : 1] - 400) > 403;
        }
        CHECK(!out && found(&t, s));
        all_box(&t, b);
        CHECK(k ? fabs((t.line.v[0].y - t.up) - (800 - t.line.v[t.line.n - 1].y - t.down)) < 6 : area > IRO_PI * 160000 * .33);
        typeset_free(&t);
    }
    form_free(o.rail);
    /* and in columns, in a box and in a triangle */
    o.fill = true;
    o.rail = form_read_as("M0 0H600L300 600Z", true);
    o.flow = FLOW_DOWN;
    typeset(f, 1, &o, &t);
    int out = 0;
    for (int i = 0; i < t.letter.n; i++) if (letter_box(&t.letter.v[i], one)) out += !shape_holds(o.rail, (one[0] + one[2]) / 2, (one[1] + one[3]) / 2);
    CHECK(!out && t.letter.n && found(&t, s));
    typeset_free(&t);
    form_free(o.rail);
}

static void others(void)
{
    static const char s[] = "A\xE6\x9B\xB8\xF0\x9F\x98\x80?";         /* Latin, a character of the east, and a face */
    Origin o = text(s);
    Typeset t;
    typeset(f, 3, &o, &t);
    CHECK(t.letter.n == 4 && t.letter.v[0].font == 0 && t.letter.v[1].font == 1 && t.letter.v[2].font == 2 && t.letter.v[3].font == 0);
    CHECK(t.letter.v[1].glyph && t.letter.v[2].glyph && found(&t, s));
    typeset_free(&t);
    const Font *some[3] = { f[0], NULL, f[2] };         /* one that is not in this computer */
    typeset(some, 3, &o, &t);
    CHECK(t.letter.v[1].glyph == 0 && t.letter.v[1].font == 0 && t.letter.v[2].font == 2);
    typeset_free(&t);
}

static void quick(void)
{
    char s[6001];
    LARGE_INTEGER a, b, hz;
    for (int i = 0; i < 6000; i++) s[i] = i % 6 == 5 ? ' ' : (char)('a' + i % 23);
    s[6000] = 0;
    QueryPerformanceFrequency(&hz);
    for (int k = 0; k < 2; k++) {
        if (!k) s[90] = 0; else s[90] = 'a';
        Origin o = text(s);
        Typeset t;
        o.place = TEXT_INSIDE;
        o.fill = true;
        o.rail = shape_ellipse(0, 0, 900, 900);
        double ms = 1e9;                /* the best one: the others may have waited for something else */
        for (int i = 0; i < 5; i++) {
            QueryPerformanceCounter(&a);
            typeset(f, 1, &o, &t);
            QueryPerformanceCounter(&b);
            typeset_free(&t);
            ms = fmin(ms, (double)(b.QuadPart - a.QuadPart) * 1000 / (double)hz.QuadPart);
        }
        printf("  filling a circle with %d letters: %.2f ms\n", k ? 6000 : 90, ms);
        CHECK(ms < (k ? 1200 : 60));    /* 40 here, and up to 500 in the shared machines that check each change */
        form_free(o.rail);
    }
}

int main(void)
{
    f[0] = font_open("C:\\Windows\\Fonts\\arial.ttf", 0);
    f[1] = font_open("C:\\Windows\\Fonts\\msgothic.ttc", 0);
    if (!f[1]) f[1] = font_open("C:\\Windows\\Fonts\\YuGothR.ttc", 0);
    f[2] = font_open("C:\\Windows\\Fonts\\seguisym.ttf", 0);
    if (!f[0] || !f[1] || !f[2]) { printf("text_test: without its fonts\n"); return 0; }
    columns();
    curve();
    boxes();
    filling();
    others();
    quick();
    for (int i = 0; i < 3; i++) font_close((Font *)f[i]);
    return REPORT("text");
}
