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
    CHECK(!strcmp(e.s, "hola se\xC3\xB1" "al\nfin") && e.at == e.n);
    e.at = e.mark = 9;                                  /* after the n with its tilde */
    CHECK(editing_back(&e, 9, false) == 7 && editing_ahead(&e, 7, false) == 9 && editing_back(&e, 9, true) == 5);
    editing_word(&e, 6);
    CHECK(editing_from(&e) == 5 && editing_to(&e) == 11);
    editing_insert(&e, "");
    CHECK(!strcmp(e.s, "hola \nfin") && e.at == 5);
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

static void lines(const Font *f)
{
    Typeset t;
    char text[] = "Una l\xC3\xADnea\n\ncon tres palabras largas";
    Origin o = { .kind = ORIGIN_TEXT, .size = 100, .text = text };
    typeset(f, &o, &t);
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
        typeset(f, &o, &t);
        CHECK(fabs(t.line.v[2].x + wide * (a == TEXT_CENTER ? .5 : 1)) < 1e-6 && fabs(t.line.v[2].width - wide) < 1e-6);
        typeset_free(&t);
    }
    /* in a box nothing goes out, and nothing is lost */
    o.wide = wide * .6;
    typeset(f, &o, &t);
    CHECK(t.line.n > 3);
    for (int i = 0; i < t.line.n; i++) {
        const Line *l = &t.line.v[i];
        CHECK(l->width <= o.wide + 1e-6 && fabs(l->x + l->width - o.wide) < 1e-6);
        CHECK(i + 1 == t.line.n ? l->to == t.n : t.line.v[i + 1].from == l->to || (t.line.v[i + 1].from == l->to + 1 && text[l->to] == '\n'));
    }
    typeset_free(&t);
    o.wide = 1;                                         /* not even one letter fits */
    typeset(f, &o, &t);
    CHECK(t.line.n >= 20 && t.line.v[t.line.n - 1].to == t.n);
    typeset_free(&t);
    o.wide = 0;
    o.align = TEXT_LEFT;
    o.tracking = 100;
    typeset(f, &o, &t);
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
