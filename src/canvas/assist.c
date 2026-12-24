#include "canvas/assist.h"

Assist assist = { .rulers = true, .guides = true, .snap = true, .to_guides = true, .to_edges = true, .to_middle = true, .range = 8, .force = 70 };

static const struct { const char *key; bool *v; } flags[] = {
    { "rulers", &assist.rulers }, { "guides", &assist.guides }, { "locked", &assist.locked }, { "snap", &assist.snap },
    { "toGuides", &assist.to_guides }, { "toEdges", &assist.to_edges }, { "toMiddle", &assist.to_middle }, { "strokes", &assist.strokes },
};

void assist_save(JsonOut *w, const char *key)
{
    jw_begin(w, key, '{');
    for (int i = 0; i < COUNT(flags); i++) jw_bool(w, flags[i].key, *flags[i].v);
    jw_num(w, "range", assist.range);
    jw_num(w, "force", assist.force);
    jw_end(w, '}');
}

void assist_load(const Json *j)
{
    for (int i = 0; i < COUNT(flags); i++) *flags[i].v = json_bool(j, flags[i].key, *flags[i].v);
    assist.range = fclamp((float)json_num(j, "range", assist.range), 1, 60);
    assist.force = fclamp((float)json_num(j, "force", assist.force), 0, 100);
}
