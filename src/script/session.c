#include "script/session.h"
#include "app/commands.h"
#include "core/str.h"
#include "files/export.h"
#include "files/project_file.h"
#include "i18n/lang.h"
#include "platform/win.h"

typedef struct { char *text; SessionDone done; void *user; bool ok; StrBuf out; ScriptError e; Host h; } Run;

static ScriptEnv env;                   /* of the paint thread */
static volatile bool stop;
static int running;

void session_start(void) { paint_after = host_follow; }
void session_stop(void) { stop = running > 0; }
bool session_busy(void) { return running > 0; }
void session_end(void) { script_env_free(&env); memset(&env, 0, sizeof env); }

static bool run(void *arg)
{
    Run *r = arg;
    r->ok = host_run(&env, &r->h, r->text, &r->out, &r->e, &stop);
    return r->ok;
}

static void ended(void *arg)
{
    Run *r = arg;
    if (!--running) stop = false;
    if (r->done) r->done(r->ok, r->out.n ? r->out.s : "", &r->e, r->user);
    for (int i = 0; r->ok && i < r->h.after.n; i++) command_run(r->h.after.v[i]);
    host_free(&r->h);
    sb_free(&r->out);
    mem_free(r->text);
    mem_free(r);
}

void session_run(const char *text, SessionDone done, void *user)
{
    Run *r = mem_alloc(sizeof *r);
    r->text = mem_strdup(text);
    r->done = done;
    r->user = user;
    running++;
    paint_run(run, ended, r);
}

void session_why(const ScriptError *e, char *out, size_t cap)
{
    if (e->what[0]) snprintf(out, cap, "%s (%s)", tr(e->why), e->what); else str_copy(out, cap, tr(e->why));
}

/* ---- without a window ---- */

typedef struct { const char *const *set; int n; ScriptError *e; ScriptEnv env; } Values;

static bool put_values(void *arg)
{
    Values *v = arg;
    bool ok = true;
    for (int i = 0; ok && i < v->n; i++) {
        Host h = { 0 };
        /* a value for something that is not a parameter would go nowhere, and nobody would know */
        char name[64];
        size_t k = strspn(v->set[i], " "), len = strcspn(v->set[i] + k, " =.[(\n");
        const char *then = v->set[i] + k + len;
        then += strspn(then, " ");
        str_copy(name, imin((int)len + 1, (int)sizeof name), v->set[i] + k);
        if (*then == '=' && then[1] != '=' && !strchr(v->set[i], '\n') && rules_named(run_project()->rules, name) < 0
            && !(name[0] == 'd' && atoi(name + 1) > 0 && atoi(name + 1) <= run_project()->canvas.v[run_project()->active]->relation.n)) {
            *v->e = (ScriptError){ .line = 1, .col = 1, .why = "script.unknown" };
            str_copy(v->e->what, sizeof v->e->what, name);
            return false;
        }
        StrBuf out = { 0 };
        ok = host_run(&v->env, &h, v->set[i], &out, v->e, NULL);
        sb_free(&out);
        host_free(&h);
    }
    return ok;
}

const char *session_export(const char *path, const char *const *set, int n, const char *out, ScriptError *e)
{
    const char *why = NULL, *dot = strrchr(out, '.');
    int f = 0;
    while (f < FORMAT_COUNT && (!dot || _stricmp(dot + 1, format_ids[f]))) f++;
    if (f == FORMAT_COUNT) return "script.format";
    Project *p = project_load(path, &why);
    if (!p) return why;
    for (int i = 0; i < p->canvas.n; i++) nest_arrange(p->canvas.v[i]);
    Values v = { .set = set, .n = n, .e = e };
    p = paint_run_alone(p, put_values, &v);
    script_env_free(&v.env);
    if (!p) return e->why;
    Project *frozen = project_freeze(p);
    ExportOptions o = { .format = (Format)f, .color = export_best((Format)f, p->mode, p->print), .quality = 92, .alpha = true, .profile = true };
    why = export_canvas(frozen, p->active, &o, out);
    project_free(frozen);
    project_free(p);
    return why;
}
