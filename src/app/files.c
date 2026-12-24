#include "app/files.h"
#include "app/app.h"
#include "core/str.h"
#include "doc/paint.h"
#include "dock/dock.h"
#include "files/project_file.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "platform/file_dialog.h"
#include "platform/fs.h"
#include "ui/dialog.h"
#include "ui/widgets.h"
#include "window/window.h"
#include <shlobj.h>

static char path[1024];                 /* of the project on the screen */
static char coming[1024];               /* of the one that was sent to the paint thread */
static u32 id, saved;
static bool busy, quitting;

/* What was asked for when there was something to save. */
static struct { void (*fn)(void *); void (*drop)(void *); void *arg; } next;

const char *files_path(void) { return path; }
bool files_changed(void) { return project_current() && project_current()->id == id && paint_changes() != saved; }

void files_project_came(void)
{
    const Project *p = project_current();
    if ((p ? p->id : 0) == id) return;
    id = p ? p->id : 0;
    saved = 0;
    str_copy(path, sizeof path, p ? coming : "");
}

void files_folder(char *out, size_t cap)
{
    str_copy(out, cap, path);
    char *cut = strrchr(out, '\\');
    if (cut) { *cut = 0; return; }
    PWSTR w = NULL;
    *out = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Pictures, 0, NULL, &w))) {
        char *s = wide_to_utf8(w);
        str_copy(out, cap, s);
        mem_free(s);
    }
    CoTaskMemFree(w);
}

static void go_on(void)
{
    void (*fn)(void *) = next.fn;
    next.fn = NULL;
    if (fn) fn(next.arg);
}

static void forget_next(void)
{
    if (next.fn && next.drop) next.drop(next.arg);
    next.fn = NULL;
}

static void put(Project *p, const char *from)
{
    str_copy(coming, sizeof coming, from);
    dock_open("canvas");
    paint_open(p);
}

/* ---- saving ---- */

typedef struct { char path[1024]; u32 id, changes; bool ok; } Save;

static void save_done(void *arg)
{
    Save *s = arg;
    busy = false;
    if (s->ok && s->id == id) {
        saved = s->changes;
        str_copy(path, sizeof path, s->path);
    }
    notice_say(tr(s->ok ? "file.saved" : "file.error.write"), !s->ok);
    if (s->ok) go_on(); else forget_next();
    mem_free(s);
    ui_dirty_all();
}

static void save_job(Project *p, void *arg)
{
    Save *s = arg;
    if (p) { s->id = p->id; s->changes = p->changes; s->ok = project_save(p, s->path); }
    project_free(p);
    jobs_to_ui(save_done, s);
}

static void save_to(const char *to)
{
    Save *s = mem_alloc(sizeof *s);
    str_copy(s->path, sizeof s->path, to);
    busy = true;
    notice_say(tr("file.saving"), false);
    paint_freeze(save_job, s);
}

static void save_chosen(const char *to, void *u) { (void)u; if (to) save_to(to); else forget_next(); }

void files_save(bool other)
{
    const Project *p = project_current();
    if (!p || busy) return;
    if (path[0] && !other) { save_to(path); return; }
    char folder[1024];
    files_folder(folder, sizeof folder);
    file_ask(&(FileAsk){ .owner = window_handle(), .save = true, .title = tr("file.save"), .kind = { { "Iro", "*.iro" } }, .kinds = 1, .folder = folder, .name = p->name, .ext = "iro", .done = save_chosen });
}

/* ---- asking before losing something ---- */

static void ask_view(Rect c, void *user)
{
    (void)user;
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    char s[256];
    snprintf(s, sizeof s, tr("file.ask.text"), project_current() ? project_current()->name : "");
    draw_paragraph(c, TEXT_BODY, theme.muted, s, true);
    Answer a = dialog_foot(foot, tr("file.save"), true, tr("file.ask.no"));
    if (a == DIALOG_STAY) return;
    dialog_close();
    if (a == DIALOG_NO) forget_next();
    else if (a == DIALOG_THIRD) go_on();
    else files_save(false);
}

static void when_safe(void (*fn)(void *), void (*drop)(void *), void *arg)
{
    if (dialog_is_open()) dialog_close();
    forget_next();
    next.fn = fn;
    next.drop = drop;
    next.arg = arg;
    if (files_changed()) dialog_open("file.ask", 400, 136, ask_view, NULL); else go_on();
}

static void do_new(void *p) { put(p, ""); }
static void drop_new(void *p) { project_free(p); }
void files_new(Project *p) { when_safe(do_new, drop_new, p); }

static void do_close(void *u) { (void)u; paint_open(NULL); }
void files_close(void) { if (project_current()) when_safe(do_close, NULL, NULL); }

static void do_quit(void *u) { (void)u; quitting = true; window_close(); }

bool files_can_quit(void)
{
    if (quitting || (!busy && !files_changed())) return true;
    if (busy) { forget_next(); next.fn = do_quit; next.drop = NULL; }       /* when it has finished saving */
    else when_safe(do_quit, NULL, NULL);
    return false;
}

/* ---- opening ---- */

typedef struct { char path[1024]; Project *p; const char *why; } Load;

static void load_done(void *arg)
{
    Load *l = arg;
    if (l->p) put(l->p, l->path); else notice_say(tr(l->why), true);
    mem_free(l);
}

static void load_job(void *arg)
{
    Load *l = arg;
    l->p = project_load(l->path, &l->why);
    jobs_to_ui(load_done, l);
}

static void do_open(void *arg) { jobs_run_blocking(load_job, arg); }

static void open_chosen(const char *from, void *u)
{
    (void)u;
    if (!from) return;
    Load *l = mem_alloc(sizeof *l);
    str_copy(l->path, sizeof l->path, from);
    when_safe(do_open, mem_free, l);
}

void files_open(const char *from)
{
    if (from) { open_chosen(from, NULL); return; }
    char folder[1024];
    files_folder(folder, sizeof folder);
    file_ask(&(FileAsk){ .owner = window_handle(), .title = tr("file.open"), .kind = { { "Iro", "*.iro" } }, .kinds = 1, .folder = path[0] ? folder : NULL, .done = open_chosen });
}
