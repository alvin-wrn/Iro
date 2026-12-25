#include "media/typeset.h"
#include "core/str.h"

void typeset_free(Typeset *t)
{
    vec_free(&t->letter);
    vec_free(&t->line);
    mem_free(t->caret);
    memset(t, 0, sizeof *t);
}

void typeset(const Font *f, const Origin *o, Typeset *t)
{
    memset(t, 0, sizeof *t);
    const char *text = o->text ? o->text : "";
    double k = o->size / font_units(f), extra = o->tracking * o->size / 1000, gap = 0;
    double step = o->leading > 0 ? o->leading * o->size : (font_ascent(f) - font_descent(f) + font_gap(f)) * k;
    t->n = (int)strlen(text);
    t->caret = mem_alloc((size_t)(t->n + 1) * sizeof *t->caret);
    t->up = font_ascent(f) * k;
    t->down = -font_descent(f) * k;
    int space = font_glyph(f, ' ');
    for (int from = 0; from <= t->n;) {
        /* letters one after another until the line ends, or does not fit */
        Line l = { .from = from, .y = t->line.n * step };
        int first = t->letter.n, prev = -1, cut = -1, cut_letters = 0, at = from;
        double x = 0, cut_width = 0, ink = 0;
        bool wrapped = false;
        while (at < t->n && text[at] != '\n') {
            const char *s = text + at;
            u32 cp = utf8_next(&s);
            int next = (int)(s - text), g = cp == '\t' ? space : font_glyph(f, cp);
            bool blank = cp == ' ' || cp == '\t';
            const Form *form = blank ? NULL : origin_form(o, at, cp);
            double wide = form ? form->advance * o->size : cp == '\t' ? font_advance(f, space) * k * 4 : font_advance(f, g) * k;
            if (prev >= 0) x += font_kern(f, prev, g) * k;
            if (o->wide > 0 && !blank && x + wide > o->wide && at > from) {
                wrapped = true;
                if (cut > from) { at = cut; t->letter.n = cut_letters; ink = cut_width; }     /* after the last space */
                break;
            }
            for (int i = at; i < next; i++) t->caret[i] = x;
            if (!blank) vec_push(&t->letter, ((Letter){ g, at, x, l.y, form }));
            x += wide + extra;
            if (blank) { cut = next; cut_letters = t->letter.n; cut_width = ink; }
            else ink = x - extra;
            prev = g;
            at = next;
        }
        if (!wrapped) t->caret[at] = x;
        l.to = at;
        l.width = wrapped ? ink : fmax(ink, at == t->n || text[at] == '\n' ? x - (at > from ? extra : 0) : ink);
        gap = (o->wide > 0 ? o->wide : 0) - l.width;
        l.x = o->align == TEXT_LEFT ? 0 : o->align == TEXT_CENTER ? gap / 2 : gap;
        for (int i = first; i < t->letter.n; i++) t->letter.v[i].x += l.x;
        for (int i = from; i < at + !wrapped; i++) t->caret[i] += l.x;
        vec_push(&t->line, l);
        from = wrapped ? at : at + 1;
    }
    t->box[0] = t->line.v[0].x;
    t->box[2] = t->box[0] + t->line.v[0].width;
    for (int i = 1; i < t->line.n; i++) {
        t->box[0] = fmin(t->box[0], t->line.v[i].x);
        t->box[2] = fmax(t->box[2], t->line.v[i].x + t->line.v[i].width);
    }
    if (o->wide > 0) { t->box[0] = fmin(t->box[0], 0); t->box[2] = fmax(t->box[2], o->wide); }
    t->box[1] = -t->up;
    t->box[3] = t->line.v[t->line.n - 1].y + t->down;
}

int typeset_line(const Typeset *t, int at)
{
    int i = t->line.n - 1;
    while (i > 0 && t->line.v[i].from > at) i--;
    return i;
}

int typeset_at(const Typeset *t, double x, double y)
{
    int i = 0;
    while (i + 1 < t->line.n && y > (t->line.v[i].y + t->down + t->line.v[i + 1].y - t->up) / 2) i++;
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
