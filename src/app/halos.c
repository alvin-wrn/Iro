#include "app/halos.h"
#include "app/config.h"
#include "core/str.h"
#include "files/effects_json.h"
#include "platform/fs.h"

typedef struct { char name[64]; Fx fx; } Mine;
static VEC(Mine) all;
static bool loaded;

static void load(void)
{
    char path[600];
    size_t n;
    JsonDoc d;
    if (loaded) return;
    loaded = true;
    config_file("halos.json", path, sizeof path);
    char *text = fs_read(path, &n);
    if (!text) return;
    if (json_parse(&d, text, n)) {
        json_each(j, json_get(d.root, "mine")) {
            Effects *e = effects_read(json_get(j, "effects"));
            Mine m;
            str_copy(m.name, sizeof m.name, json_str(j, "name", ""));
            if (e && e->v[0].kind == FX_HALO && m.name[0]) { m.fx = e->v[0]; vec_push(&all, m); }
            effects_free(e);
        }
        json_free(&d);
    }
    mem_free(text);
}

static void save(void)
{
    JsonOut w = { 0 };
    char path[600];
    jw_begin(&w, NULL, '{');
    jw_begin(&w, "mine", '[');
    for (int i = 0; i < all.n; i++) {
        Effects *e = effects_new(NULL);
        e->v[e->n++] = all.v[i].fx;
        jw_begin(&w, NULL, '{');
        jw_str(&w, "name", all.v[i].name);
        effects_write(&w, e);
        jw_end(&w, '}');
        effects_free(e);
    }
    jw_end(&w, ']');
    jw_end(&w, '}');
    config_file("halos.json", path, sizeof path);
    fs_write(path, w.sb.s, w.sb.n);
    sb_free(&w.sb);
}

int halos_count(void) { load(); return all.n; }
const char *halos_name(int i) { return all.v[i].name; }
const Fx *halos_at(int i) { return &all.v[i].fx; }

void halos_keep(const char *name, const Fx *f)
{
    load();
    Mine m = { .fx = *f };
    str_copy(m.name, sizeof m.name, name);
    m.fx.off = false;
    int i = 0;
    while (i < all.n && strcmp(all.v[i].name, m.name)) i++;
    if (i < all.n) all.v[i] = m; else vec_push(&all, m);
    save();
}

void halos_forget(int i)
{
    if (i < 0 || i >= all.n) return;
    vec_remove(&all, i);
    save();
}
