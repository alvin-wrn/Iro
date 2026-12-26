/* Fonts: names, outlines, pairs and lines of text. With "dump" and a file, writes
   what was understood of it, to be compared with another program. */
#include "core/editing.h"
#include "core/str.h"
#include "files/woff.h"
#include "media/fonts.h"
#include "media/typeset.h"
#include "platform/fs.h"
#include "platform/win.h"
#include "test.h"

static double area(const Path *p)
{
    double a = 0;
    for (int i = 0; i < p->sub.n; i++) {
        Sub s = p->sub.v[i];
        const Pt *q = p->pt.v + s.first;
        for (int k = 0; k < s.n; k++) { Pt u = q[k], v = q[(k + 1) % s.n]; a += (double)u.x * v.y - (double)v.x * u.y; }
    }
    return a / 2;
}

static int dump(const char *file)
{
    size_t n;
    char *d = fs_read(file, &n);
    u8 *w = d ? woff_read((u8 *)d, n, &n) : NULL;
    if (w) d = (char *)w;
    Font *f = d ? font_open_memory(d, n, 0) : NULL;
    FontNames is;
    if (!f) { puts("no"); return 1; }
    if (!font_names(f, &is)) puts("no name");
    printf("name\t%s\t%s\t%d\t%d\n", is.family, is.style, is.weight, is.italic);
    Path p = { 0 };
    for (int g = 0; g < 65536; g++) {
        float box[4] = { 0 };
        path_reset(&p, .01f);
        bool ok = font_outline(f, g, &p, box);
        if (!ok && g > 0 && font_advance(f, g) == 0 && g > 20000) break;
        if (ok) printf("g\t%d\t%d\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\n", g, font_advance(f, g), area(&p), box[0], box[1], box[2], box[3]);
    }
    static const char pairs[] = "AVToWaPaLTYoTaAWVAr.f'11AYa.k-";
    for (int i = 0; pairs[i + 1]; i++) for (int k = 0; pairs[k]; k++) printf("k\t%c%c\t%d\n", pairs[i], pairs[k], font_kern(f, font_glyph(f, (u32)pairs[i]), font_glyph(f, (u32)pairs[k])));
    font_close(f);
    return 0;
}

static void editing(void)
{
    Editing e = { 0 };
    editing_begin(&e, "hola");
    editing_insert(&e, " se\xC3\xB1" "al\r\nfin");
    CHECK(!strcmp(e.s, "hola se\xC3\xB1" "al\nfin") && e.c.v[0].at == e.n);
                                    /* after the n with its tilde */
    CHECK(editing_back(&e, 9, false) == 7 && editing_ahead(&e, 7, false) == 9 && editing_back(&e, 9, true) == 5);
    editing_put(&e, 7, 7);
    editing_word(&e);
    CHECK(caret_from(e.c.v[0]) == 5 && caret_to(e.c.v[0]) == 11);
    editing_insert(&e, "");
    CHECK(!strcmp(e.s, "hola \nfin") && e.c.v[0].at == 5);
    CHECK(editing_undo(&e) && !strcmp(e.s, "hola se\xC3\xB1" "al\nfin") && editing_undo(&e) && !strcmp(e.s, "hola") && !editing_undo(&e));
    CHECK(editing_redo(&e) && editing_redo(&e) && !strcmp(e.s, "hola \nfin") && !editing_redo(&e));
    editing_undo(&e);
    editing_insert(&e, "x");
    CHECK(!editing_redo(&e));
    CHECK(editing_back(&e, 0, false) == 0 && editing_ahead(&e, e.n, true) == e.n);
    for (int i = 0; i < 1000; i++) editing_insert(&e, "a");
    int n = 0;
    while (editing_undo(&e)) n++;
    CHECK(n == 300);
    editing_end(&e);
}

/* The carets, as "at-mark" one after another, the main one with a star. */
static bool are(const Editing *e, const char *want)
{
    char s[400] = "";
    for (int i = 0; i < e->c.n; i++) snprintf(s + strlen(s), sizeof s - strlen(s), "%s%d-%d%s", i ? " " : "", e->c.v[i].at, e->c.v[i].mark, i == e->main ? "*" : "");
    if (strcmp(s, want)) printf("carets %s, not %s\n", s, want);
    return !strcmp(s, want);
}

static void several(void)
{
    Editing e = { 0 };
    editing_begin(&e, "one two one, someone one");
    editing_put(&e, 1, 1);
    CHECK(editing_next(&e) && are(&e, "3-0*"));                          /* first, the word */
    CHECK(editing_next(&e) && are(&e, "3-0 11-8*"));
    CHECK(editing_next(&e) && are(&e, "3-0 11-8 24-21*"));              /* not inside another word */
    CHECK(!editing_next(&e));
    editing_insert(&e, "1");
    CHECK(!strcmp(e.s, "1 two 1, someone 1") && are(&e, "1-1 7-7 18-18*"));
    editing_insert(&e, "a\nb\nc");                                      /* a line for each */
    CHECK(!strcmp(e.s, "1a two 1b, someone 1c"));
    CHECK(editing_undo(&e) && editing_undo(&e) && !strcmp(e.s, "one two one, someone one") && are(&e, "3-0 11-8 24-21*"));
    char *s = editing_chosen(&e);
    CHECK(!strcmp(s, "one\none\none"));
    mem_free(s);
    editing_alone(&e);
    CHECK(are(&e, "24-21*"));
    editing_put(&e, 0, 3);                                              /* chosen by hand: anywhere */
    CHECK(editing_next(&e) && editing_next(&e) && are(&e, "0-3 8-11 17-20*"));
    editing_put(&e, 4, 4);
    editing_also(&e, 2);
    editing_also(&e, 9);
    CHECK(are(&e, "2-2 4-4 9-9*"));
    editing_also(&e, 4);
    CHECK(are(&e, "2-2 9-9*"));
    editing_also(&e, 9);
    editing_also(&e, 2);
    CHECK(are(&e, "2-2*"));                                             /* one always stays */
    editing_also(&e, 5);
    e.c.v[1].mark = 1;
    editing_tidy(&e);
    CHECK(are(&e, "5-1*"));                                             /* the one that was reached is part of it */
    /* two that touch are two; erasing back from neighbours does not take more than one each */
    editing_put(&e, 2, 1);
    editing_also(&e, 3);
    e.c.v[1].mark = 2;
    editing_tidy(&e);
    CHECK(e.c.n == 2);
    editing_insert(&e, "");
    CHECK(!strcmp(e.s, "o two one, someone one") && are(&e, "1-1*"));
    editing_begin(&e, "");
    CHECK(!editing_next(&e) && are(&e, "0-0*"));
    editing_end(&e);
}

/* Where Ctrl and the arrows stop, going back from the end and then ahead. */
static bool stops(const char *text, const char *want)
{
    Editing e = { 0 };
    char s[200] = "";
    editing_begin(&e, text);
    for (int i = e.n; i > 0;) { i = editing_back(&e, i, true); snprintf(s + strlen(s), sizeof s - strlen(s), "%d ", i); }
    strcat(s, "|");
    for (int i = 0; i < e.n;) { i = editing_ahead(&e, i, true); snprintf(s + strlen(s), sizeof s - strlen(s), " %d", i); }
    editing_end(&e);
    if (strcmp(s, want)) printf("%s: %s, not %s\n", text, s, want);
    return !strcmp(s, want);
}

static void words(void)
{
    CHECK(stops("1920", "0 | 4"));
    CHECK(stops("1920 px", "5 0 | 5 7"));
    CHECK(stops("-12.50 cm", "7 1 0 | 1 7 9"));
    CHECK(stops("doc.width = 3", "12 10 4 3 0 | 3 4 10 12 13"));
    CHECK(stops("one\n  two", "6 4 3 0 | 3 6 9"));
    CHECK(stops("don't, no", "7 5 0 | 5 7 9"));
    CHECK(stops("\xC2\xBFqu\xC3\xA9? s\xC3\xAD", "8 6 2 0 | 2 6 8 11"));
}

static void lines(const Font *f)
{
    Typeset t;
    char text[] = "Una l\xC3\xADnea\n\ncon tres palabras largas";
    Origin o = { .kind = ORIGIN_TEXT, .size = 100, .text = text };
    typeset(&f, 1, &o, &t);
    CHECK(t.line.n == 3 && t.line.v[1].from == t.line.v[1].to && t.n == (int)strlen(text) && t.line.v[2].to == t.n);
    CHECK(t.caret[0] == 0 && t.caret[t.n] > t.caret[t.n - 1] && t.line.v[1].y > t.up && fabs(t.line.v[2].y - 2 * t.line.v[1].y) < 1e-6);
    double wide = t.line.v[2].width;
    /* each place between letters is found where it is */
    int wrong = 0;
    for (int i = 0; i <= t.n; i++) if (((u8)text[i] & 0xC0) != 0x80) wrong += typeset_at(&t, t.caret[i], t.line.v[typeset_line(&t, i)].y) != i;
    CHECK(!wrong);
    typeset_free(&t);
    /* at the right and in the middle it ends where it has to */
    for (int a = TEXT_CENTER; a <= TEXT_RIGHT; a++) {
        o.align = (TextAlign)a;
        typeset(&f, 1, &o, &t);
        CHECK(fabs(t.line.v[2].x + wide * (a == TEXT_CENTER ? .5 : 1)) < 1e-6 && fabs(t.line.v[2].width - wide) < 1e-6);
        typeset_free(&t);
    }
    /* in a box nothing goes out, and nothing is lost */
    o.wide = wide * .6;
    typeset(&f, 1, &o, &t);
    CHECK(t.line.n > 3);
    for (int i = 0; i < t.line.n; i++) {
        const Line *l = &t.line.v[i];
        CHECK(l->width <= o.wide + 1e-6 && fabs(l->x + l->width - o.wide) < 1e-6);
        CHECK(i + 1 == t.line.n ? l->to == t.n : t.line.v[i + 1].from == l->to || (t.line.v[i + 1].from == l->to + 1 && text[l->to] == '\n'));
    }
    typeset_free(&t);
    o.wide = 1;                                         /* not even one letter fits */
    typeset(&f, 1, &o, &t);
    CHECK(t.line.n >= 20 && t.line.v[t.line.n - 1].to == t.n);
    typeset_free(&t);
    o.wide = 0;
    o.align = TEXT_LEFT;
    o.tracking = 100;
    typeset(&f, 1, &o, &t);
    CHECK(fabs(t.line.v[2].width - wide - 10 * (t.line.v[2].to - t.line.v[2].from - 1)) < 1e-6);
    typeset_free(&t);
}

static void broken(const char *file)
{
    size_t n;
    char *d = fs_read(file, &n);
    u32 r = 7;
    if (!d) return;
    if (n > 200000) n = 200000;
    for (int k = 0; k < 300; k++) {                     /* it may draw anything, but not fall */
        u8 *c = mem_alloc(n);
        memcpy(c, d, n);
        for (int i = 0; i < 40; i++) { r = r * 1664525 + 1013904223; c[(r >> 7) % (i < 20 ? 2000 : n)] = (u8)(r >> 24); }
        size_t m;
        mem_free(woff_read(c, n, &m));
        Font *f = font_open_memory(c, k & 1 ? n : n / 2, 0);
        Path p = { 0 };
        FontNames is;
        float box[4];
        if (f) {
            font_names(f, &is);
            for (int g = 0; g < 120; g++) { path_reset(&p, 1); font_outline(f, g, &p, box); font_kern(f, g, g + 1); }
        }
        path_free(&p);
        font_close(f);
        mem_free(c);
    }
    mem_free(d);
    CHECK(true);
}

/* The same font as the web would send it, with nothing pressed. */
static void web(const char *path)
{
    size_t n, m;
    u8 *d = (u8 *)fs_read(path, &n);
    if (!d) return;
    int tables = d[4] << 8 | d[5];
    StrBuf b = { 0 };
    u8 head[44] = { 'w', 'O', 'F', 'F', 0, 1, 0, 0 };
    head[13] = (u8)tables;
    sb_add(&b, (char *)head, 44);
    u32 from = 44 + (u32)tables * 20 - (12 + (u32)tables * 16);
    for (int i = 0; i < tables; i++) {
        const u8 *r = d + 12 + i * 16;
        u32 at = ((u32)r[8] << 24 | (u32)r[9] << 16 | (u32)r[10] << 8 | r[11]) + from;
        u8 a[4] = { (u8)(at >> 24), (u8)(at >> 16), (u8)(at >> 8), (u8)at };
        sb_add(&b, (const char *)r, 4);
        sb_add(&b, (char *)a, 4);
        sb_add(&b, (const char *)r + 12, 4);
        sb_add(&b, (const char *)r + 12, 4);
        sb_add(&b, (const char *)r + 4, 4);
    }
    sb_add(&b, (char *)d + 12 + tables * 16, n - 12 - (size_t)tables * 16);
    u8 *o = woff_read((u8 *)b.s, b.n, &m);
    Font *f = font_open(path, 0), *g = o ? font_open_memory(o, m, 0) : NULL;
    CHECK(f && g);
    int wrong = 0;
    for (int i = 0; f && g && i < 300; i++) {
        Path p = { 0 }, q = { 0 };
        float x[4], y[4];
        path_reset(&p, 1);
        path_reset(&q, 1);
        wrong += font_outline(f, i, &p, x) != font_outline(g, i, &q, y) || area(&p) != area(&q) || font_advance(f, i) != font_advance(g, i);
        path_free(&p);
        path_free(&q);
    }
    CHECK(!wrong);
    font_close(f);
    font_close(g);
    mem_free(o);
    sb_free(&b);
    mem_free(d);
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "dump")) return dump(argv[2]);
    char file[MAX_PATH + 32];
    GetWindowsDirectoryA(file, MAX_PATH);
    strcat(file, "\\Fonts\\arial.ttf");
    Font *f = font_open(file, 0);
    FontNames is;
    CHECK(f && font_names(f, &is) && !strcmp(is.family, "Arial") && !strcmp(is.style, "Regular") && is.weight == 400 && !is.italic);
    editing();
    several();
    words();
    if (f) {
        CHECK(font_kern(f, font_glyph(f, 'A'), font_glyph(f, 'V')) < 0 && !font_kern(f, font_glyph(f, 'H'), font_glyph(f, 'H')));
        lines(f);
    }
    font_close(f);
    web(file);
    broken(file);
    if (argc == 2) broken(argv[1]);
    return REPORT("font");
}
