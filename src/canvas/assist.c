#include "canvas/assist.h"

Assist assist = { .rulers = true, .guides = true, .snap = true, .to_guides = true, .to_edges = true, .to_middle = true, .to_grid = true, .aspect = true, .ties = true, .strokes = true,
                  .range = 8, .force = 70, .grid_step = 64, .grid_parts = 4, .grid_strength = 40, .grid_color = 0xFF3FB6D9 };

const char *const overlay_ids[OVERLAYS] = { "thirds", "golden", "spiral", "diagonals", "triangles", "center", "safe" };

static const struct { const char *key; bool *v; } flags[] = {
    { "rulers", &assist.rulers }, { "guides", &assist.guides }, { "locked", &assist.locked }, { "snap", &assist.snap },
    { "toGuides", &assist.to_guides }, { "toEdges", &assist.to_edges }, { "toMiddle", &assist.to_middle }, { "alongGuides", &assist.strokes },
    { "grid", &assist.grid }, { "toGrid", &assist.to_grid }, { "aspect", &assist.aspect }, { "ties", &assist.ties }, { "percent", &assist.percent }, { "pixels", &assist.pixels },
};

void assist_save(JsonOut *w, const char *key)
{
    jw_begin(w, key, '{');
    for (int i = 0; i < COUNT(flags); i++) jw_bool(w, flags[i].key, *flags[i].v);
    jw_num(w, "range", assist.range);
    jw_num(w, "force", assist.force);
    jw_num(w, "gridStep", assist.grid_step);
    jw_num(w, "gridParts", assist.grid_parts);
    jw_num(w, "gridStrength", assist.grid_strength);
    char s[16];
    snprintf(s, sizeof s, "#%06X", assist.grid_color & 0xFFFFFF);
    jw_str(w, "gridColor", s);
    jw_num(w, "overlayTurn", assist.overlay_turn);
    jw_num(w, "angleUnit", assist.angle_unit);
    jw_begin(w, "overlays", '[');
    for (int i = 0; i < OVERLAYS; i++) if (assist.overlay[i]) jw_str(w, NULL, overlay_ids[i]);
    jw_end(w, ']');
    jw_end(w, '}');
}

void assist_load(const Json *j)
{
    for (int i = 0; i < COUNT(flags); i++) *flags[i].v = json_bool(j, flags[i].key, *flags[i].v);
    assist.range = fclamp((float)json_num(j, "range", assist.range), 1, 60);
    assist.force = fclamp((float)json_num(j, "force", assist.force), 0, 100);
    assist.grid_step = fclamp((float)json_num(j, "gridStep", assist.grid_step), 1, 32768);
    assist.grid_parts = fclamp((float)json_num(j, "gridParts", assist.grid_parts), 1, 32);
    assist.grid_strength = fclamp((float)json_num(j, "gridStrength", assist.grid_strength), 5, 100);
    parse_hex_color(json_str(j, "gridColor", ""), &assist.grid_color);
    assist.angle_unit = iclamp((int)json_num(j, "angleUnit", 0), 0, 3);
    assist.overlay_turn = iclamp((int)json_num(j, "overlayTurn", 0), 0, 3);
    json_each(o, json_get(j, "overlays"))
        for (int i = 0; i < OVERLAYS; i++) if (o->type == JSON_STR && !strcmp(o->str, overlay_ids[i])) assist.overlay[i] = true;
}
