#include "app/templates.h"
#include "app/config.h"
#include "core/json.h"
#include "i18n/lang.h"
#include "platform/fs.h"
#include "platform/win.h"

static VEC(Template) all;
static int last_mine;

int template_groups(void) { return GROUP_FIRST + preset_group_count; }
const char *template_group_name(int g) { return g == GROUP_FAVORITES ? "templates.favorites" : g == GROUP_MINE ? "templates.mine" : preset_groups[g - GROUP_FIRST].name; }

static Template first(int g, int i)
{
    const Preset *p = &preset_groups[g].v[i];
    Template t = { .group = GROUP_FIRST + g, .w = p->w, .h = p->h, .dpi = p->dpi, .aspect = p->aspect ? p->aspect : 1, .unit = p->unit, .mode = (int)p->mode, .paper = 1, .ratio = preset_groups[g].ratio };
    snprintf(t.id, sizeof t.id, "%s/%s", preset_groups[g].name + 8, p->name);           /* without "presets." */
    str_copy(t.name, sizeof t.name, p->name);
    return t;
}

static void read_one(const Json *j, Template *t)
{
    str_copy(t->name, sizeof t->name, json_str(j, "name", t->name));
    t->w = fmax(1e-3, json_num(j, "width", t->w));
    t->h = fmax(1e-3, json_num(j, "height", t->h));
    t->dpi = fmin(9600, fmax(1, json_num(j, "dpi", t->dpi)));
    t->aspect = fmin(10, fmax(.1, json_num(j, "pixelAspect", t->aspect)));
    t->unit = unit_find(json_str(j, "unit", unit_names[t->unit]));
    for (int i = 0; i < CM_COUNT; i++) if (!strcmp(json_str(j, "mode", ""), color_mode_ids[i])) t->mode = i;
    for (int i = 0; i < PRINT_COUNT; i++) if (!strcmp(json_str(j, "print", ""), print_ids[i])) t->print = i;
    t->paper = iclamp((int)json_num(j, "background", t->paper), 0, 3);
    t->changed = true;
}

static void load(void)
{
    if (all.n) return;
    for (int g = 0; g < preset_group_count; g++) for (int i = 0; i < preset_groups[g].n; i++) { Template t = first(g, i); vec_push(&all, t); }
    char path[600];
    size_t n;
    JsonDoc d;
    config_file("templates.json", path, sizeof path);
    char *text = fs_read(path, &n);
    if (!text) return;
    if (json_parse(&d, text, n)) {
        json_each(j, json_get(d.root, "mine")) {
            Template t = { .group = GROUP_MINE, .w = 1000, .h = 1000, .dpi = 72, .aspect = 1, .paper = 1 };
            str_copy(t.id, sizeof t.id, json_str(j, "id", ""));
            if (strncmp(t.id, "mine/", 5) || template_find(t.id)) continue;
            last_mine = imax(last_mine, atoi(t.id + 5));
            read_one(j, &t);
            vec_push(&all, t);
        }
        json_each(j, json_get(d.root, "changed")) { Template *t = template_find(json_str(j, "id", "")); if (t) read_one(j, t); }
        json_each(j, json_get(d.root, "favorites")) { Template *t = j->type == JSON_STR ? template_find(j->str) : NULL; if (t) t->favorite = true; }
        json_each(j, json_get(d.root, "hidden")) { Template *t = j->type == JSON_STR ? template_find(j->str) : NULL; if (t) t->hidden = true; }
        json_free(&d);
    }
    mem_free(text);
}

static void write_one(JsonOut *w, const Template *t)
{
    jw_begin(w, NULL, '{');
    jw_str(w, "id", t->id);
    jw_str(w, "name", t->name);
    jw_num(w, "width", t->w);
    jw_num(w, "height", t->h);
    jw_str(w, "unit", unit_names[t->unit]);
    jw_num(w, "dpi", t->dpi);
    jw_num(w, "pixelAspect", t->aspect);
    jw_str(w, "mode", color_mode_ids[t->mode]);
    jw_str(w, "print", print_ids[t->print]);
    jw_num(w, "background", t->paper);
    jw_end(w, '}');
}

void templates_save(void)
{
    JsonOut w = { 0 };
    char path[600];
    jw_begin(&w, NULL, '{');
    for (int k = 0; k < 4; k++) {
        static const char *const keys[] = { "mine", "changed", "favorites", "hidden" };
        jw_begin(&w, keys[k], '[');
        for (int i = 0; i < all.n; i++) {
            const Template *t = &all.v[i];
            if (k == 0 && t->group == GROUP_MINE) write_one(&w, t);
            if (k == 1 && t->group != GROUP_MINE && t->changed) write_one(&w, t);
            if ((k == 2 && t->favorite) || (k == 3 && t->hidden)) jw_str(&w, NULL, t->id);
        }
        jw_end(&w, ']');
    }
    jw_end(&w, '}');
    config_file("templates.json", path, sizeof path);
    fs_write(path, w.sb.s, w.sb.n);
    sb_free(&w.sb);
}

int template_count(void) { load(); return all.n; }
Template *template_at(int i) { return &all.v[i]; }

Template *template_find(const char *id)
{
    load();
    for (int i = 0; i < all.n; i++) if (!strcmp(all.v[i].id, id)) return &all.v[i];
    return NULL;
}

bool template_in(const Template *t, int g) { return !t->hidden && (g == GROUP_FAVORITES ? t->favorite : t->group == g); }

void template_about(const Template *t, char *out, size_t cap)
{
    if (t->ratio) snprintf(out, cap, "%.4g : %.4g", t->w, t->h);
    else snprintf(out, cap, "%.6g \xC3\x97 %.6g %s", t->w, t->h, unit_names[t->unit]);
}

/* Without capitals nor accents: "poster" finds "Póster". */
static void plain(const char *s, char *out, int cap)
{
    wchar_t *w = utf8_to_wide(s), d[400];
    int n = FoldStringW(MAP_COMPOSITE, w, -1, d, COUNT(d)), k = 0;
    mem_free(w);
    for (int i = 0; i < n && d[i]; i++) if (d[i] < 0x300 || d[i] > 0x36F) d[k++] = d[i];
    d[k] = 0;
    CharLowerBuffW(d, (DWORD)k);
    char *u = wide_to_utf8(d);
    str_copy(out, (size_t)cap, u);
    mem_free(u);
}

bool template_matches(const Template *t, const char *search)
{
    char about[96], text[400], where[400], want[200];
    template_about(t, about, sizeof about);
    snprintf(text, sizeof text, "%s %s %gx%g %s", tr(t->name), about, t->w, t->h, tr(template_group_name(t->group)));
    plain(text, where, sizeof where);
    plain(search, want, sizeof want);
    for (char *w = strtok(want, " "); w; w = strtok(NULL, " ")) if (!strstr(where, w)) return false;    /* every word */
    return true;
}

Template *template_add(const Template *like)
{
    load();
    Template t = *like;
    snprintf(t.id, sizeof t.id, "mine/%d", ++last_mine);
    str_copy(t.name, sizeof t.name, tr(like->name));
    t.group = GROUP_MINE;
    t.changed = true;
    t.favorite = t.hidden = false;
    vec_push(&all, t);
    templates_save();
    return &all.v[all.n - 1];
}

void template_changed(Template *t) { t->changed = true; templates_save(); }

void template_restore(const char *id)
{
    Template *t = template_find(id);
    if (!t || t->group == GROUP_MINE) return;
    const PresetGroup *g = &preset_groups[t->group - GROUP_FIRST];
    for (int i = 0; i < g->n; i++) {
        Template f = first(t->group - GROUP_FIRST, i);
        if (strcmp(f.id, id)) continue;
        f.favorite = t->favorite;
        *t = f;
        break;
    }
    templates_save();
}

int template_hidden_in(int g)
{
    int n = 0;
    for (int i = 0; i < all.n; i++) n += all.v[i].hidden && all.v[i].group == g;
    return n;
}

void template_unhide(int g)
{
    for (int i = 0; i < all.n; i++) if (all.v[i].group == g) all.v[i].hidden = false;
    templates_save();
}