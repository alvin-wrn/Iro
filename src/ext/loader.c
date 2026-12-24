#include "app/commands.h"
#include "core/str.h"
#include "doc/paint.h"
#include "ext/ext.h"
#include "ext/ext_internal.h"
#include "jobs/jobs.h"
#include "panels/panel.h"
#include "platform/win.h"
#include "tools/tool.h"
#include "ui/ui.h"

typedef struct {
    IroExtension api;                   /* first: self is also the owner of what it adds */
    char id[64], folder[600], dll[600];
    HMODULE module;
    void (*done)(const char *, const char *);
} Ext;

static VEC(Ext *) all;
static int loading;

static void take_away(Ext *e)
{
    if (e->api.closing) e->api.closing(&e->api);
    paint_wait();                       /* a filter of it may be running */
    ext_wait_jobs();
    commands_remove_owner(e);
    panels_remove_owner(e);
    tools_remove_owner(e);
    if (e->module) FreeLibrary(e->module);
    ui_dirty_all();
}

static void opened(void *arg)
{
    Ext *e = arg;
    const char *error = NULL;
    loading--;
    IroExtensionFn fn = e->module ? (IroExtensionFn)(void (*)(void))GetProcAddress(e->module, "iro_extension") : NULL;
    if (!e->module) error = "addon.error.load";
    else if (!fn) error = "addon.error.entry";
    else if (!fn(&ext_host, &e->api)) error = "addon.error.refused";
    char id[64];
    void (*done)(const char *, const char *) = e->done;
    memcpy(id, e->id, sizeof id);
    if (error) {
        take_away(e);
        mem_free(e);
    } else vec_push(&all, e);
    ui_dirty_all();
    if (done) done(id, error);
}

static void open_dll(void *arg)
{
    Ext *e = arg;
    wchar_t *w = utf8_to_wide(e->dll);
    /* it may bring DLLs beside it, but never takes them from the current folder */
    e->module = LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    mem_free(w);
    jobs_to_ui(opened, e);
}

void ext_load(const char *id, const char *folder, const char *dll, void (*done)(const char *, const char *))
{
    Ext *e = mem_alloc(sizeof *e);
    str_copy(e->id, sizeof e->id, id);
    snprintf(e->folder, sizeof e->folder, "%s", folder);
    snprintf(e->dll, sizeof e->dll, "%s\\%s", folder, dll);
    for (char *p = e->dll; *p; p++) if (*p == '/') *p = '\\';
    e->api.id = e->id;
    e->api.folder = e->folder;
    e->done = done;
    loading++;
    jobs_run_blocking(open_dll, e);
}

void ext_unload(const char *id)
{
    for (int i = 0; i < all.n; i++) {
        if (strcmp(all.v[i]->id, id)) continue;
        Ext *e = all.v[i];
        vec_remove(&all, i);
        take_away(e);
        mem_free(e);
        return;
    }
}

void ext_unload_all(void) { while (all.n) ext_unload(all.v[all.n - 1]->id); }

bool ext_loaded(const char *id)
{
    for (int i = 0; i < all.n; i++) if (!strcmp(all.v[i]->id, id)) return true;
    return false;
}

int ext_loading(void) { return loading; }
