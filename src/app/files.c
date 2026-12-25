#include "app/files.h"
#include "app/app.h"
#include "app/library.h"
#include "core/str.h"
#include "doc/paint.h"
#include "dock/dock.h"
#include "files/picture.h"
#include "files/project_file.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "media/media.h"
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

typedef struct { char path[1024]; u32 id, changes; int missing; bool ok; } Save;

static void save_done(void *arg)
{
    Save *s = arg;
    busy = false;
    if (s->ok) library_used(s->path);
    if (s->ok && s->id == id) {
        saved = s->changes;
        str_copy(path, sizeof path, s->path);
    }
    notice_say(tr(!s->ok ? "file.error.write" : s->missing ? "file.saved.missing" : "file.saved"), !s->ok || s->missing);
    if (s->ok) go_on(); else forget_next();
    mem_free(s);
    ui_dirty_all();
}

static void save_job(Project *p, void *arg)
{
    Save *s = arg;
    if (p) { s->id = p->id; s->changes = p->changes; s->ok = project_save(p, s->path, &s->missing); }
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

/* A project with its folder gets one of its own the first time, unless it was
   already put in one called like it. */
static void save_chosen(const char *to, void *u)
{
    (void)u;
    const Project *p = project_current();
    char s[1024], *name;
    if (!to || !p) { forget_next(); return; }
    str_copy(s, sizeof s, to);
    if (p->media == MEDIA_FOLDER && (name = strrchr(s, '\\')) != NULL) {
        char stem[260];
        str_copy(stem, sizeof stem, name + 1);
        char *dot = strrchr(stem, '.');
        if (dot) *dot = 0;
        *name = 0;
        const char *parent = strrchr(s, '\\');
        if (!parent || _stricmp(parent + 1, stem)) {
            size_t n = strlen(s);
            snprintf(s + n, sizeof s - n, "\\%s", stem);
            fs_mkdirs(s);
        }
        size_t n = strlen(s);
        snprintf(s + n, sizeof s - n, "\\%s.iro", stem);
        if (fs_exists(s) && _stricmp(s, to)) { notice_say(tr("file.error.exists"), true); forget_next(); return; }
    }
    save_to(s);
}

static bool fits(Media m)               /* the file it has is of the kind it needs */
{
    const char *dot = strrchr(path, '.');
    return path[0] && dot && (_stricmp(dot + 1, "irop") == 0) == (m == MEDIA_PACK);
}

void files_save(bool other)
{
    const Project *p = project_current();
    if (!p || busy) return;
    if (fits(p->media) && !other) { save_to(path); return; }
    const char *ext = project_ext(p->media);
    char folder[1024];
    files_folder(folder, sizeof folder);
    file_ask(&(FileAsk){ .owner = window_handle(), .save = true, .title = tr("file.save"), .kind = { { "Iro", p->media == MEDIA_PACK ? "*.irop" : "*.iro" } }, .kinds = 1, .folder = folder, .name = p->name, .ext = ext, .done = save_chosen });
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

/* Where a new one goes: never over what is already there. */
typedef struct { Project *p; char folder[600], name[200]; } New;

static void do_new(void *arg)
{
    New *n = arg;
    Media m = n->p->media;
    put(n->p, "");
    if (n->folder[0]) {
        char to[1024];
        for (int i = 1; i < 1000; i++) {
            char name[220];
            snprintf(name, sizeof name, i > 1 ? "%s %d" : "%s", n->name, i);
            snprintf(to, sizeof to, "%s\\%s%s%s", n->folder, name, m == MEDIA_FOLDER ? "" : ".", m == MEDIA_FOLDER ? "" : project_ext(m));
            if (fs_exists(to)) continue;
            if (m == MEDIA_FOLDER) {
                size_t k = strlen(to);
                snprintf(to + k, sizeof to - k, "\\%s.iro", name);
            }
            break;
        }
        char *cut = strrchr(to, '\\');
        *cut = 0;
        fs_mkdirs(to);
        *cut = '\\';
        save_to(to);
    }
    mem_free(n);
}

static void drop_new(void *arg) { New *n = arg; project_free(n->p); mem_free(n); }

void files_new(Project *p, const char *folder)
{
    New *n = mem_alloc(sizeof *n);
    n->p = p;
    str_copy(n->folder, sizeof n->folder, folder);
    str_copy(n->name, sizeof n->name, p->name);
    size_t k = 0;
    for (char *s = n->name; *s; s++) { if (strchr("\\/:*?\"<>|", *s) || (unsigned char)*s < 32) *s = '-'; if (*s != ' ' && *s != '.') k = (size_t)(s - n->name) + 1; }
    n->name[k] = 0;                     /* Windows takes away dots and spaces at the end */
    if (!k) str_copy(n->name, sizeof n->name, "Iro");
    when_safe(do_new, drop_new, n);
}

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

typedef struct { char path[1024], layer[64]; bool picture; Project *p; const char *why; } Load;

static void load_done(void *arg)
{
    Load *l = arg;
    if (l->p && l->picture) put(l->p, "");      /* its file is another one, still to be chosen */
    else if (l->p) { put(l->p, l->path); library_used(l->path); } else notice_say(tr(l->why), true);
    mem_free(l);
}

/* PNG counts in metres, and 96 comes back as 95.99. */
static double tidy_dpi(double v) { return fabs(v - floor(v + .5)) < .05 ? floor(v + .5) : floor(v * 100 + .5) / 100; }

/* A project of its size, with it in a layer. */
static Project *from_picture(Load *l)
{
    Picture q;
    if (!picture_read_file(l->path, &q, &l->why)) return NULL;
    char name[96];
    const char *cut = strrchr(l->path, '\\');
    str_copy(name, sizeof name, cut ? cut + 1 : l->path);
    char *dot = strrchr(name, '.');
    if (dot && dot != name) *dot = 0;
    Project *p = project_new(name, CM_RGB, PRINT_COATED, q.dpi > 0 ? tidy_dpi(q.dpi) : 72, UNIT_PX);
    Canvas *c = canvas_make(name, q.w, q.h, 0, l->layer);
    store_free(c->layer.v[0].store);
    c->layer.v[0].store = placed_from(q.px, q.w, q.h);
    project_add(p, c, 0);
    picture_free(&q);
    return p;
}

static void load_job(void *arg)
{
    Load *l = arg;
    if (l->picture) l->p = from_picture(l); else l->p = project_load(l->path, &l->why);
    jobs_to_ui(load_done, l);
}

static void do_open(void *arg) { jobs_run_blocking(load_job, arg); }

static void open_chosen(const char *from, void *u)
{
    (void)u;
    if (!from) return;
    Load *l = mem_alloc(sizeof *l);
    str_copy(l->path, sizeof l->path, from);
    str_copy(l->layer, sizeof l->layer, tr("paper"));
    l->picture = picture_is_file(from);
    when_safe(do_open, mem_free, l);
}

void files_open(const char *from)
{
    if (from) { open_chosen(from, NULL); return; }
    char folder[1024];
    files_folder(folder, sizeof folder);
    file_ask(&(FileAsk){ .owner = window_handle(), .title = tr("file.open"), .kind = { { tr("file.kinds"), "*.iro;*.irop;" PICTURE_PATTERNS }, { "Iro", "*.iro;*.irop" }, { tr("picture.kind"), PICTURE_PATTERNS } }, .kinds = 3, .folder = path[0] ? folder : NULL, .done = open_chosen });
}
