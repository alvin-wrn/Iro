#include "app/library.h"
#include "app/config.h"
#include "core/json.h"
#include "jobs/jobs.h"
#include "platform/fs.h"
#include "render/render.h"
#include "ui/ui.h"
#include <time.h>

#define MOST 100

LibraryPrefs library_prefs;
static VEC(Recent *) all;

int library_count(void) { return all.n; }
Recent *library_at(int i) { return all.v[i]; }

void library_load(void)
{
    char path[600];
    size_t n;
    JsonDoc d;
    config_file("library.json", path, sizeof path);
    char *text = fs_read(path, &n);
    if (!text) return;
    if (json_parse(&d, text, n)) {
        library_prefs.projects_list = json_bool(d.root, "projectsAsList", false);
        library_prefs.templates_list = json_bool(d.root, "templatesAsList", false);
        library_prefs.per_cm = json_bool(d.root, "perCentimeter", false);
        str_copy(library_prefs.folder, sizeof library_prefs.folder, json_str(d.root, "folder", ""));
        json_each(j, json_get(d.root, "recent")) {
            const char *s = json_str(j, "path", "");
            if (!*s || all.n >= MOST) continue;
            Recent *r = mem_alloc(sizeof *r);
            str_copy(r->path, sizeof r->path, s);
            r->when = (i64)json_num(j, "when", 0);
            vec_push(&all, r);
        }
        json_free(&d);
    }
    mem_free(text);
}

void library_save(void)
{
    JsonOut w = { 0 };
    char path[600];
    jw_begin(&w, NULL, '{');
    jw_bool(&w, "projectsAsList", library_prefs.projects_list);
    jw_bool(&w, "templatesAsList", library_prefs.templates_list);
    jw_bool(&w, "perCentimeter", library_prefs.per_cm);
    jw_str(&w, "folder", library_prefs.folder);
    jw_begin(&w, "recent", '[');
    for (int i = 0; i < all.n; i++) {
        jw_begin(&w, NULL, '{');
        jw_str(&w, "path", all.v[i]->path);
        jw_num(&w, "when", (double)all.v[i]->when);
        jw_end(&w, '}');
    }
    jw_end(&w, ']');
    jw_end(&w, '}');
    config_file("library.json", path, sizeof path);
    fs_write(path, w.sb.s, w.sb.n);
    sb_free(&w.sb);
}

static void drop(Recent *r)
{
    if (r->tex) texture_free(r->tex);
    mem_free(r);
}

static int find(const char *path)
{
    for (int i = 0; i < all.n; i++) if (!_stricmp(all.v[i]->path, path)) return i;
    return -1;
}

void library_used(const char *path)
{
    int i = find(path);
    Recent *r;
    if (i >= 0) { r = all.v[i]; vec_remove(&all, i); }
    else { r = mem_alloc(sizeof *r); str_copy(r->path, sizeof r->path, path); }
    r->when = (i64)time(NULL);
    r->state = LOOK_NOT;
    vec_insert(&all, 0, r);
    while (all.n > MOST) drop(all.v[--all.n]);
    library_save();
}

void library_forget(int i)
{
    drop(all.v[i]);
    vec_remove(&all, i);
    library_save();
    ui_dirty_all();
}

/* ---- their pictures ---- */

typedef struct { char path[1024]; Peek peek; bool ok; } Look;

static void looked(void *arg)
{
    Look *l = arg;
    int i = find(l->path);
    if (i >= 0) {
        Recent *r = all.v[i];
        r->state = l->ok ? LOOK_READY : LOOK_MISSING;
        r->peek = l->peek;
        r->peek.px = NULL;
        r->epoch = texture_epoch();
        if (l->peek.px) {
            if (!r->tex) r->tex = texture_new();
            texture_set(r->tex, l->peek.pw, l->peek.ph, 1, l->peek.px);
            r->rev++;
        } else if (r->tex) { texture_free(r->tex); r->tex = 0; }
        ui_dirty_all();
    }
    mem_free(l->peek.px);
    mem_free(l);
}

static void look(void *arg)
{
    Look *l = arg;
    l->ok = project_peek(l->path, &l->peek);
    jobs_to_ui(looked, l);
}

void library_look(Recent *r)
{
    if (r->state == LOOK_READY && r->epoch != texture_epoch()) r->state = LOOK_NOT;
    if (r->state != LOOK_NOT) return;
    Look *l = mem_alloc(sizeof *l);
    str_copy(l->path, sizeof l->path, r->path);
    r->state = LOOK_ASKED;
    jobs_run_blocking(look, l);
}