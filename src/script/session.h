/* Programs over the project that is open. From the interface thread. */
#ifndef IRO_SCRIPT_SESSION_H
#define IRO_SCRIPT_SESSION_H

#include "script/host.h"

void session_start(void);               /* once, before anything is opened: formulas are followed from then on */
/* Runs it after all that was asked before; the variables stay for the next one. done: on this thread
   too. out: what it printed. e: only when it failed, and then nothing has changed. */
typedef void (*SessionDone)(bool ok, const char *out, const ScriptError *e, void *user);
void session_run(const char *text, SessionDone done, void *user);
void session_stop(void);                /* the one that is running */
bool session_busy(void);
void session_end(void);                 /* when the paint thread is no more */
/* What went wrong, in the language of the interface. */
void session_why(const ScriptError *e, char *out, size_t cap);

/* From any thread, without a window: a template with other values. set: "title = \"Hello\"", one after another.
   NULL when all went well. Not while the paint thread runs. */
const char *session_export(const char *project, const char *const *set, int n, const char *out, ScriptError *e);

#endif
