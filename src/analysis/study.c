#include "analysis/study.h"

Study *study_of(const Look *l)
{
    Study *s = mem_alloc(sizeof *s);
    weight_make(&s->weight, l);
    lines_make(&s->lines, l);
    colors_make(&s->colors, l, &s->weight);
    return s;
}

Study *study_new(const Project *p, const Canvas *c)
{
    Look *l = look_new(c, p->aspect, p->mode, p->print);
    Study *s = study_of(l);
    look_free(l);
    return s;
}

void study_free(Study *s)
{
    if (!s) return;
    weight_free(&s->weight);
    lines_free(&s->lines);
    colors_free(&s->colors);
    mem_free(s);
}
