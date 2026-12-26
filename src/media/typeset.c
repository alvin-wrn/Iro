#include "media/typeset.h"
#include "core/str.h"

#define HEAD .88                /* how much of a letter that stands is over the line it would stand on */
#define TAIL .12

void typeset_free(Typeset *t)
{
    vec_free(&t->letter);
    vec_free(&t->line);
    mem_free(t->caret);
    rail_free(t->rail);
    memset(t, 0, sizeof *t);
}

/* ---- letters ---- */

static bool in(u32 c, u32 a, u32 b) { return c >= a && c <= b; }

/* Those of the east, which stand in a column. */
static bool eastern(u32 c)
{
    return in(c, 0x1100, 0x11FF) || in(c, 0x2E80, 0xA4CF) || in(c, 0xA960, 0xA97F) || in(c, 0xAC00, 0xD7FF) || in(c, 0xF900, 0xFAFF) || in(c, 0xFE30, 0xFE4F)
        || in(c, 0xFF01, 0xFF60) || in(c, 0xFFE0, 0xFFE6) || in(c, 0x20000, 0x3FFFF);
}
static bool picture(u32 c) { return in(c, 0x2600, 0x27BF) || in(c, 0x1F000, 0x1FAFF); }
/* Brackets and long lines: they lie unless the font has another one for columns. */
static bool turns(u32 c)
{
    return in(c, 0x3008, 0x3011) || in(c, 0x3014, 0x301F) || c == 0x3030 || c == 0x30A0 || c == 0x30FC || c == 0xFF08 || c == 0xFF09 || c == 0xFF0D
        || in(c, 0xFF1A, 0xFF1E) || c == 0xFF3B || c == 0xFF3D || c == 0xFF3F || in(c, 0xFF5B, 0xFF60) || c == 0xFFE3;
}
/* No line begins with these. */
static bool closes(u32 c)
{
    static const u16 all[] = { 0x3001, 0x3002, 0x3009, 0x300B, 0x300D, 0x300F, 0x3011, 0x3015, 0x3017, 0x3019, 0x301B, 0x301C, 0x30FB, 0x30FC, 0x3005, 0xFF01, 0xFF09, 0xFF0C, 0xFF0E, 0xFF1A, 0xFF1B, 0xFF1F, 0xFF3D, 0xFF5D,
        0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7 };
    for (int i = 0; i < COUNT(all); i++) if (all[i] == c) return true;
    return false;
}
static bool opens(u32 c) { return c == 0x3008 || c == 0x300A || c == 0x300C || c == 0x300E || c == 0x3010 || c == 0x3014 || c == 0x3016 || c == 0x3018 || c == 0xFF08 || c == 0xFF3B || c == 0xFF5B; }
static bool unseen(u32 c) { return in(c, 0xFE00, 0xFE0F) || in(c, 0x200B, 0x200D) || c == 0xFEFF || c == 0x2060; }

/* Where it has ink, for lines that are measured by it. */
static void ink_of(const Font *f, Item *i, double size)
{
    double b[4] = { 0 };
    if (i->form) form_box(i->form, b);
    else {
        Path p = { 0 };
        float is[4];
        double k = 1. / font_units(f);
        path_reset(&p, 100);
        if (font_outline(f, i->glyph, &p, is) && is[2] > is[0] && is[3] > is[1]) { b[0] = is[0] * k; b[1] = -is[3] * k; b[2] = is[2] * k; b[3] = -is[1] * k; }
        path_free(&p);
    }
    if (i->stands) {
        double half = i->half, mid = (TAIL - HEAD) / 2;
        const double now[4] = { b[1] + HEAD, mid + half - b[2], b[3] + HEAD, mid + half - b[0] };
        if (b[2] > b[0]) memcpy(b, now, sizeof b);
    }
    for (int q = 0; q < 4; q++) i->ink[q] = b[q] * size;
}

static void items(Setting *s, const Font *const *f, int fonts)
{
    const Origin *o = s->o;
    const char *text = o->text ? o->text : "";
    double at = 0;
    int prev = -1, prev_font = 0;
    u32 before = 0;
    s->v = mem_alloc((size_t)(s->t->n + 1) * sizeof *s->v);
    for (const char *c = text; *c;) {
        Item *i = &s->v[s->n++];
        *i = (Item){ .at = (int)(c - text) };
        u32 cp = utf8_next(&c);
        i->next = (int)(c - text);
        i->start = at;
        i->may = before == ' ' || before == '\t';
        if (cp == '\n') { i->hard = i->blank = true; prev = -1; before = 0; continue; }
        i->blank = cp == ' ' || cp == '\t' || cp == 0x3000 || unseen(cp);
        i->may |= (eastern(cp) || eastern(before)) && before && !closes(cp) && !opens(before) && !unseen(cp);
        before = cp;
        i->form = i->blank ? NULL : origin_form(o, i->at, cp);
        i->glyph = font_glyph(f[0], cp == '\t' ? ' ' : cp);
        for (int k = 1; k < fonts && !i->glyph; k++) if (f[k] && (i->glyph = font_glyph(f[k], cp == '\t' ? ' ' : cp)) != 0) i->font = k;
        const Font *of = f[i->font];
        double k = s->size / font_units(of);
        if (s->t->columns && !i->blank) {
            i->stands = o->flow == FLOW_UPRIGHT || eastern(cp) || picture(cp);
            int other = i->stands && !i->form ? font_standing(of, i->glyph) : 0;
            if (other) i->glyph = other; else if (turns(cp)) i->stands = false;
        }
        i->wide = unseen(cp) ? 0 : i->form ? i->form->advance * s->size : font_advance(of, i->glyph) * k * (cp == '\t' ? 4 : 1);
        i->half = i->form ? i->form->advance / 2 : font_advance(of, i->glyph) * .5 / font_units(of);
        if (i->stands) i->wide = s->size * (HEAD + TAIL);
        else if (prev >= 0 && prev_font == i->font) i->start = at += font_kern(of, prev, i->glyph) * k;
        if (o->fill && !i->blank) ink_of(of, i, s->size);
        prev = i->stands ? -1 : i->glyph;
        prev_font = i->font;
        at = i->start + i->wide + (i->wide > 0 ? s->extra : 0);
    }
    s->v[s->n] = (Item){ .at = s->t->n, .next = s->t->n, .start = at, .hard = true, .blank = true };
}

int setting_cut(const Setting *s, int a, double room, bool *broken)
{
    int last = a;
    *broken = false;
    for (int i = a; ; i++) {
        const Item *v = &s->v[i];
        if (v->hard) return i;
        if (v->may && i > a) last = i;
        if (v->blank || i == a || setting_x(s, a, i) + v->wide <= room) continue;
        *broken = last == a;            /* in the middle of a word */
        return last > a ? last : i;
    }
}

void setting_put(Setting *s, Cut c, double x, double y, double k)
{
    Typeset *t = s->t;
    const Item *end = &s->v[c.b];
    double ink = 0, all = setting_x(s, c.a, c.b);
    for (int i = c.a; i < c.b; i++) {
        const Item *v = &s->v[i];
        double from = x + setting_x(s, c.a, i) * k;
        for (int b = v->at; b < v->next; b++) t->caret[b] = from;
        if (v->blank) continue;
        Letter l = { .glyph = v->glyph, .at = v->at, .font = v->font, .line = t->line.n, .x = from, .y = y, .k = s->size * k, .c = 1, .flat = from, .form = v->form };
        if (v->stands) {                /* its middle goes along the middle of the column */

            l.c = 0;
            l.s = -1;
            l.x += HEAD * l.k;
            l.y += (v->half + (TAIL - HEAD) / 2) * l.k;
        }
        vec_push(&t->letter, l);
        ink = setting_x(s, c.a, i) + v->wide;
    }
    Line l = { .from = s->v[c.a].at, .to = end->at, .x = x, .y = y, .width = k * ink, .k = k, .up = t->up * k, .down = t->down * k };
    if (end->hard) {
        t->caret[end->at] = x + all * k;
        l.width = k * fmax(ink, all - (c.b > c.a ? s->extra : 0));
    }
    vec_push(&t->line, l);
}

/* ---- in a box, or in none ---- */

static void plain(Setting *s)
{
    Typeset *t = s->t;
    const Origin *o = s->o;
    double room = t->rail && !(s->measure > 0) ? rail_length(t->rail) : s->measure, y = 0;
    for (int a = 0; a <= s->n;) {
        bool broken;
        int b = setting_cut(s, a, s->measure > 0 ? s->measure : 1e300, &broken), first = t->letter.n;
        double k = 1;
        setting_put(s, (Cut){ a, b }, 0, y, 1);
        Line *l = &t->line.v[t->line.n - 1];
        if (o->fill && room > 0 && l->width > 0) {              /* along a curve */
            k = room / l->width;
            t->letter.n = first;
            t->line.n--;
            setting_put(s, (Cut){ a, b }, 0, y += t->line.n ? t->up * k - t->up : 0, k);
            l = &t->line.v[t->line.n - 1];
        }
        double gap = room - l->width, x = o->align == TEXT_LEFT ? 0 : o->align == TEXT_CENTER ? gap / 2 : gap;
        l->x = x;
        for (int i = first; i < t->letter.n; i++) { t->letter.v[i].x += x; t->letter.v[i].flat += x; }
        for (int i = l->from; i < l->to + s->v[b].hard; i++) t->caret[i] += x;
        y += s->step * k;
        a = b + s->v[b].hard;
    }
}

static void lower(Setting *s, int from, double by)
{
    Typeset *t = s->t;
    for (int i = from; i < t->line.n; i++) t->line.v[i].y += by;
    for (int i = 0; i < t->letter.n; i++) if (t->letter.v[i].line >= from) t->letter.v[i].y += by;
}

static void stand(Setting *s)
{
    Typeset *t = s->t;
    int n = t->line.n;
    double left = s->depth - (t->line.v[n - 1].y + t->up + t->down), k = s->o->stand == TEXT_MIDDLE ? .5 : s->o->stand == TEXT_BOTTOM ? 1 : 0;
    lower(s, 0, s->top + t->up + left * k);
    if (s->o->stand == TEXT_SPREAD && n > 1 && left > 0) for (int i = 1; i < n; i++) lower(s, i, left / (n - 1));
}

/* Columns to the right: each line changes places with that of the other side. */
static void mirrored(Setting *s)
{
    Typeset *t = s->t;
    double axis = s->depth > 0 ? s->top + s->depth / 2 : (t->down - t->up) / 2;
    double *by = mem_alloc((size_t)t->line.n * sizeof *by);
    for (int i = 0; i < t->line.n; i++) { Line *l = &t->line.v[i]; by[i] = 2 * axis - 2 * l->y + l->up - l->down; l->y += by[i]; }
    for (int i = 0; i < t->letter.n; i++) t->letter.v[i].y += by[t->letter.v[i].line];
    mem_free(by);
}

/* ---- from one plane to the other ---- */

static void frame(const Typeset *t, double x, double p[2], double way[2])
{
    if (t->rail) { rail_at(t->rail, x, p, way); return; }
    p[0] = t->columns ? 0 : x; p[1] = t->columns ? x : 0;
    way[0] = !t->columns; way[1] = t->columns;
}

void typeset_to(const Typeset *t, double x, double y, double *px, double *py)
{
    double p[2], w[2];
    frame(t, x, p, w);
    *px = p[0] - w[1] * y;
    *py = p[1] + w[0] * y;
}

void typeset_from(const Typeset *t, double px, double py, double *x, double *y)
{
    if (t->rail) rail_near(t->rail, px, py, x, y);
    else { *x = t->columns ? py : px; *y = t->columns ? -px : py; }
}

static void place(Setting *s)
{
    Typeset *t = s->t;
    for (int i = 0, k = 0; i < t->letter.n; i++) {
        Letter *l = &t->letter.v[i];
        while (s->v[k].at < l->at) k++;
        double mid = l->flat + s->v[k].wide * t->line.v[l->line].k / 2, dx = l->x - mid, dy = l->y, p[2], w[2], c = l->c;
        frame(t, mid, p, w);
        l->x = p[0] + w[0] * dx - w[1] * dy;
        l->y = p[1] + w[1] * dx + w[0] * dy;
        l->c = w[0] * c - w[1] * l->s;
        l->s = w[1] * c + w[0] * l->s;
    }
}

void typeset(const Font *const *f, int fonts, const Origin *o, Typeset *t)
{
    memset(t, 0, sizeof *t);
    double k = o->size / font_units(f[0]);
    Setting s = { .t = t, .o = o, .size = o->size, .extra = o->tracking * o->size / 1000 };
    t->columns = o->flow != FLOW_ACROSS;
    if (o->place == TEXT_ALONG) t->rail = rail_new(o->rail);
    s.step = o->leading > 0 ? o->leading * o->size : (font_ascent(f[0]) - font_descent(f[0]) + font_gap(f[0])) * k;
    s.measure = t->rail ? 0 : t->columns ? o->high : o->wide;
    s.depth = t->rail ? 0 : t->columns ? o->wide : o->high;
    s.top = t->columns ? -s.depth : 0;
    t->n = o->text ? (int)strlen(o->text) : 0;
    t->caret = mem_alloc((size_t)(t->n + 1) * sizeof *t->caret);
    t->up = font_ascent(f[0]) * k;
    t->down = -font_descent(f[0]) * k;
    items(&s, f, fonts);

    if (t->rail || !setting_fill(&s)) {
        plain(&s);
        if (s.depth > 0) stand(&s);
    }
    if (t->columns && o->rightward) mirrored(&s);
    if (t->rail) {
        lower(&s, 0, -o->rise);
        for (int i = 0; i < t->letter.n; i++) { t->letter.v[i].x += o->slide; t->letter.v[i].flat += o->slide; }
        for (int i = 0; i < t->line.n; i++) t->line.v[i].x += o->slide;
        for (int i = 0; i <= t->n; i++) t->caret[i] += o->slide;
    }
    t->box[0] = t->box[1] = 1e300;
    t->box[2] = t->box[3] = -1e300;
    for (int i = 0; i < t->line.n; i++) {
        const Line *l = &t->line.v[i];
        t->box[0] = fmin(t->box[0], l->x);
        t->box[1] = fmin(t->box[1], l->y - l->up);
        t->box[2] = fmax(t->box[2], l->x + l->width);
        t->box[3] = fmax(t->box[3], l->y + l->down);
    }
    if (s.measure > 0) { t->box[0] = fmin(t->box[0], s.left); t->box[2] = fmax(t->box[2], s.left + s.measure); }
    if (s.depth > 0) { t->box[1] = fmin(t->box[1], s.top); t->box[3] = fmax(t->box[3], s.top + s.depth); }
    place(&s);
    mem_free(s.v);
}

/* ---- finding ---- */

int typeset_line(const Typeset *t, int at)
{
    int i = t->line.n - 1;
    while (i > 0 && t->line.v[i].from > at) i--;
    return i;
}

int typeset_at(const Typeset *t, double x, double y)
{
    int i = 0;
    double near_ = 1e300;
    for (int k = 0; k < t->line.n; k++) {       /* in order downwards or upwards, whatever their size */
        const Line *l = &t->line.v[k];
        double d = fmax(l->y - l->up - y, y - l->y - l->down);
        if (d < 0) d = fabs(y - l->y - (l->down - l->up) / 2) * 1e-6 - 1;
        if (d < near_) { near_ = d; i = k; }
    }
    const Line *l = &t->line.v[i];
    bool wrapped = i + 1 < t->line.n && t->line.v[i + 1].from == l->to;
    int best = l->from;
    double most = 1e300;
    /* the end of a line that goes on is the beginning of the next one */
    for (int k = l->from; k <= l->to - wrapped; k++) {
        double d = fabs(t->caret[k] - x);
        if (d < most) { most = d; best = k; }
    }
    return best;
}
