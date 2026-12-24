#include "addons/addons.h"
#include "app/config.h"
#include "core/json.h"
#include "ext/ext.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "platform/fs.h"
#include "platform/resource.h"

static VEC(Addon *) all;        /* pointers: they stay put while the list grows */
static char folder[512];
static void (*on_change)(void);
static CatalogState catalog = CATALOG_WAITING;
static bool scanned;

int addons_count(void) { return all.n; }
Addon *addons_at(int i) { return all.v[i]; }
CatalogState addons_catalog(void) { return catalog; }
bool addons_scanned(void) { return scanned; }

Addon *addons_find(AddonType t, const char *id)
{
    for (int i = 0; i < all.n; i++) if (all.v[i]->type == t && !strcmp(all.v[i]->id, id)) return all.v[i];
    return NULL;
}

const char *addon_about(const Addon *a) { return a->about[str_starts(lang_code(), "es")]; }
bool addon_usable(const Addon *a) { return a->builtin || a->installed[0]; }

static int compare_versions(const char *a, const char *b)
{
    int x[3] = { 0 }, y[3] = { 0 };
    sscanf(a, "%d.%d.%d", &x[0], &x[1], &x[2]);
    sscanf(b, "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}

bool addon_has_update(const Addon *a) { return a->listed && a->installed[0] && compare_versions(a->installed, a->version) < 0; }

/* The same add-on may come from three places; what the catalog says wins, but for
   what is known only here. */
static Addon *merge(const Addon *n)
{
    Addon *a = addons_find(n->type, n->id);
    if (!a) {
        a = mem_alloc(sizeof *a);
        *a = *n;
        int at = 0;
        while (at < all.n && (all.v[at]->type < a->type || (all.v[at]->type == a->type && strcmp(all.v[at]->name, a->name) < 0))) at++;
        vec_insert(&all, at, a);
        return a;
    }
    if (n->listed || (!a->listed && !a->builtin)) {
        Addon old = *a;
        *a = *n;
        a->builtin = old.builtin;
        a->enabled = old.enabled;
        a->busy = old.busy;
        a->error = old.error;
        if (old.installed[0]) memcpy(a->installed, old.installed, sizeof a->installed);
        vec_free(&old.files);
    } else if (n->installed[0]) memcpy(a->installed, n->installed, sizeof a->installed);
    return a;
}

/* ---- the disk ---- */

typedef struct { VEC(Addon) v; bool ok; } Found;

static void path_of(StrBuf *b, AddonType t, const char *id, const char *file)
{
    sb_printf(b, "%s/%s/%s%s%s", folder, addon_type_folder(t), id, file ? "/" : "", file ? file : "");
}

static void started(const char *id, const char *error)
{
    Addon *a = addons_find(ADDON_EXTENSION, id);
    if (a) { a->busy = false; a->error = error; }
    on_change();
}

static void start_extension(Addon *a)
{
    StrBuf p = { 0 };
    if (ext_loaded(a->id)) return;
    path_of(&p, a->type, a->id, NULL);
    a->busy = true;
    a->error = NULL;
    ext_load(a->id, p.s, a->entry, started);
    sb_free(&p);
}

static void scan_done(void *arg)
{
    Found *f = arg;
    for (int i = 0; i < f->v.n; i++) {
        Addon *a = merge(&f->v.v[i]);
        if (a->type != ADDON_EXTENSION) continue;
        a->enabled = !config_is_disabled(a->id);
        /* the DLL is the one on the disk, whatever a newer catalog calls it */
        str_copy(a->entry, sizeof a->entry, f->v.v[i].entry);
        if (a->enabled) start_extension(a);
    }
    vec_free(&f->v);
    mem_free(f);
    scanned = true;
    on_change();
}

static void scan(void *arg)
{
    Found *f = arg;
    for (int t = 0; t < ADDON_TYPES; t++) {
        StrBuf dir = { 0 };
        FsList list = { 0 };
        sb_printf(&dir, "%s/%s", folder, addon_type_folder((AddonType)t));
        fs_list(dir.s, &list);
        for (int i = 0; i < list.n; i++) {
            StrBuf p = { 0 };
            size_t n;
            Addon a;
            sb_printf(&p, "%s/%s/plugin.json", dir.s, list.v[i].name);
            char *text = list.v[i].dir ? fs_read(p.s, &n) : NULL;
            if (text && addon_parse(text, n, &a) && (int)a.type == t && !strcmp(a.id, list.v[i].name)) {
                memcpy(a.installed, a.version, sizeof a.installed);
                vec_free(&a.files);
                vec_push(&f->v, a);
            }
            mem_free(text);
            sb_free(&p);
        }
        vec_free(&list);
        sb_free(&dir);
    }
    jobs_to_ui(scan_done, f);
}

/* ---- the catalog ---- */

static void catalog_done(void *arg)
{
    Found *f = arg;
    for (int i = 0; i < f->v.n; i++) merge(&f->v.v[i]);
    catalog = f->ok ? CATALOG_READY : CATALOG_FAILED;
    vec_free(&f->v);
    mem_free(f);
    on_change();
}

static void ask_catalog(void *arg)
{
    Found *f = arg;
    size_t n;
    char *text = addon_fetch("index.json", 8u << 20, &n);
    JsonDoc d;
    if (text && json_parse(&d, text, n)) {
        f->ok = json_num(d.root, "schema", 0) == 1;
        if (f->ok) json_each(j, json_get(d.root, "plugins")) {
            Addon a;
            addon_from(j, &a);
            if (!a.id[0]) continue;
            a.listed = true;
            vec_push(&f->v, a);
        }
        json_free(&d);
    }
    mem_free(text);
    jobs_to_ui(catalog_done, f);
}

void addons_refresh(void)
{
    catalog = CATALOG_WAITING;
    jobs_run_blocking(ask_catalog, mem_alloc(sizeof(Found)));
}

/* The plugin.json of what is inside the program. */
static bool inside(const char *id, Addon *a)
{
    char name[80];
    size_t n;
    snprintf(name, sizeof name, "INFO_%s", id);
    const char *text = resource_get(name, &n);
    return text && addon_parse(text, n, a);
}

static void add_builtin(const char *id)
{
    Addon a;
    if (!inside(id, &a)) return;
    a.builtin = true;
    merge(&a);
}

void addons_set_folder(const char *dir) { str_copy(folder, sizeof folder, dir); }

void addons_start(void (*changed)(void))
{
    on_change = changed;
    add_builtin("en");
    add_builtin("es");
    add_builtin("iro-dark");
    jobs_run_blocking(scan, mem_alloc(sizeof(Found)));
    addons_refresh();
}

/* ---- installing and removing ---- */

static void install_over(Install *in_)
{
    Addon *a = addons_find(in_->type, in_->id);
    if (a) {
        a->busy = false;
        a->error = in_->error;
        if (!in_->error) {
            memcpy(a->installed, a->version, sizeof a->installed);
            if (a->type == ADDON_EXTENSION) { a->enabled = true; config_set_disabled(a->id, false); start_extension(a); }
        }
    }
    install_free(in_);
    on_change();
}

static void ready_to_write(Install *in_)
{
    if (in_->error) { install_over(in_); return; }
    if (in_->type == ADDON_EXTENSION) ext_unload(in_->id);      /* a loaded DLL cannot be replaced */
    install_write(in_);
}

void addons_install(Addon *a)
{
    if (a->busy || !a->files.n) return;
    Install *in_ = mem_alloc(sizeof *in_);
    StrBuf p = { 0 };
    path_of(&p, a->type, a->id, NULL);
    in_->type = a->type;
    str_copy(in_->id, sizeof in_->id, a->id);
    str_copy(in_->folder, sizeof in_->folder, p.s);
    sb_free(&p);
    for (int i = 0; i < a->files.n; i++) vec_push(&in_->files, a->files.v[i]);
    in_->fetched = ready_to_write;
    in_->written = install_over;
    a->busy = true;
    a->error = NULL;
    install_fetch(in_);
    on_change();
}

/* Only what the add-on brought: files that the user or the extension put there stay. */
void addons_remove(Addon *a)
{
    if (a->busy || !a->installed[0]) return;
    if (a->type == ADDON_EXTENSION) ext_unload(a->id);
    StrBuf p = { 0 };
    bool ok = true;
    path_of(&p, a->type, a->id, a->entry);
    ok = fs_remove(p.s) || !fs_exists(p.s);
    for (int i = 0; i < a->files.n; i++) {
        sb_free(&p);
        path_of(&p, a->type, a->id, a->files.v[i].path);
        if (strcmp(a->files.v[i].path, "plugin.json")) fs_remove(p.s);
    }
    sb_free(&p);
    path_of(&p, a->type, a->id, "plugin.json");
    if (ok) ok = fs_remove(p.s);
    sb_free(&p);
    path_of(&p, a->type, a->id, NULL);
    fs_remove_empty_dir(p.s);
    sb_free(&p);
    a->error = ok ? NULL : "addon.error.write";
    if (ok) a->installed[0] = 0;
    if (ok && !a->listed && !a->builtin)
        for (int i = 0; i < all.n; i++) if (all.v[i] == a) { vec_free(&a->files); mem_free(a); vec_remove(&all, i); break; }
    on_change();
}

void addons_enable(Addon *a, bool on)
{
    a->enabled = on;
    config_set_disabled(a->id, !on);
    if (on) start_extension(a); else ext_unload(a->id);
    on_change();
}

/* The copy on the disk is older than the one that came with this version of Iro:
   it would lack texts, or have colours that were left behind. It stays where it is. */
static bool left_behind(const Addon *a)
{
    Addon mine, disk;
    size_t n;
    if (!a->builtin || !inside(a->id, &mine)) return false;
    StrBuf p = { 0 };
    path_of(&p, a->type, a->id, "plugin.json");
    char *text = fs_read(p.s, &n);
    bool old = !text || !addon_parse(text, n, &disk) || compare_versions(disk.version, mine.version) < 0;
    mem_free(text);
    sb_free(&p);
    return old;
}

char *addon_read(const Addon *a, size_t *n)
{
    if (a->installed[0] && !left_behind(a)) {
        StrBuf p = { 0 };
        path_of(&p, a->type, a->id, a->entry);
        char *text = fs_read(p.s, n);
        sb_free(&p);
        if (text) return text;
    }
    char name[80];
    snprintf(name, sizeof name, "%s_%s", a->type == ADDON_THEME ? "THEME" : "LANG", a->id);
    const char *in_ = a->builtin ? resource_get(name, n) : NULL;
    if (!in_) return NULL;
    char *copy = mem_alloc(*n + 1);
    memcpy(copy, in_, *n);
    return copy;
}
