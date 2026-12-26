/* Running a program, or working out a formula, over the things of a host: this knows of
   numbers, texts, colours and lists, and nothing of layers or documents.

   Everything follows what it was made from. What is read from a thing or from a variable
   remembers it (Value.live), and so does all that is worked out with it; when it is given to
   another variable or to a property, that one changes when the first does. With ! it is only
   the value it has now. A property gets its formula as text, with @ and the id of each thing
   and each variable in it.

   There are no exceptions: a = a + 1 goes around itself, and is an error; a = a! + 1 is not.
   A program that fails leaves the variables as they were; the host does the same with its own.

   In each turn of an `each` its variable is what it is then, and those that are born inside are
   others in the next one: they end with the turn, and what followed them stays with what they were. */
#ifndef IRO_SCRIPT_SCRIPT_H
#define IRO_SCRIPT_SCRIPT_H

#include "core/str.h"
#include "script/syntax.h"

typedef struct Script Script;

/* A thing with sub == 0 is found by its id alone; the others are a part of one, and are got
   by the name they have in it. Those that return false have said why with script_fail. */
typedef struct {
    void *user;
    bool (*name)(Script *s, const char *name, Value *out);              /* one that is not a variable; false: nor of the host */
    bool (*find)(Script *s, u32 id, Value *out);                        /* the thing with that id, or its value; false: it is gone */
    bool (*get)(Script *s, Thing t, const char *name, Value *out);      /* a V_FUNCTION, if it is something to be called */
    bool (*set)(Script *s, Thing t, const char *name, const Value *v, const char *formula);        /* formula: or NULL */
    const char *(*formula)(Script *s, Thing t, const char *name);       /* the one it has, or NULL */
    double (*count)(Script *s, Thing t);                                /* of a list; less than 0: it is not one */
    bool (*at)(Script *s, Thing t, const Value *index, Value *out);
    bool (*put)(Script *s, Thing t, const Value *index, const Value *v);
    bool (*call)(Script *s, const Thing *on, const char *name, const Value *arg, int n, Value *out);   /* on: NULL for one of its own */
    void (*say)(Script *s, Thing t, StrBuf *out);
    /* The variables that something of the host follows are its own: the same after closing it, and back
       with whatever is undone. Without these, there are none. */
    u32 (*new_id)(Script *s);
    bool (*shared)(Script *s, int i, u32 *id, const char **name, const char **formula);        /* the one in that place; false: no more */
    void (*share)(Script *s, u32 id, const char *name, const char *formula);           /* formula: NULL, it is gone */
    bool (*uses)(Script *s, u32 id);                                    /* does any formula of a property speak of it? */
    void (*replace)(Script *s, u32 id, const char *formula);            /* in all of them, by what it was */
    bool (*end)(Script *s);             /* all is done; it can still fail. Or NULL */
    /* A name for the property of a thing, as d1 is for the value of the first relation: that thing, or 0. Or NULL */
    bool (*follows)(const char *prop);  /* given a thing, that property goes on looking at it; or NULL */
    u32 (*stands)(Script *s, const char *name, const char **property);
} ScriptHost;

/* The variables, that stay from one program to the next. */
typedef struct { char *name; Value v; u32 id, when; bool fixed, used, shared, busy; } ScriptVar;
typedef struct { VEC(ScriptVar) var; Arena arena; } ScriptEnv;
void script_env_free(ScriptEnv *env);

/* out: what it prints, and the value of its last line, if that is only a value. stop: once it is true, it ends. */
bool script_run(ScriptEnv *env, const ScriptHost *host, const char *text, StrBuf *out, ScriptError *e, const volatile bool *stop);
/* A formula, from inside of what the host is asked. */
bool script_formula(Script *s, const char *text, Value *out);
/* Only a value, that lives in the arena. */
bool script_value(const ScriptHost *host, Arena *a, const char *text, Value *out, ScriptError *e);

/* Neither: fn asks for what it wants. */
bool script_with(const ScriptHost *host, bool (*fn)(Script *s), ScriptError *e);

/* ---- for the host ---- */

void *script_user(Script *s);
const ScriptHost *script_host(Script *s);
Arena *script_arena(Script *s);
bool script_fail(Script *s, const char *why, const char *what);         /* always false */
bool script_failed(const Script *s);
/* As if the program said thing.name = v. */
bool script_set(Script *s, Thing t, const char *name, Value v);
/* false, and an error that says `what`, if it is another kind. */
bool script_number(Script *s, const Value *v, const char *what, double *out);
bool script_text(Script *s, const Value *v, const char *what, const char **out);     /* numbers and the like too, as they are said */
void script_say(Script *s, const Value *v, StrBuf *out);
void script_write(const Expr *n, StrBuf *out);          /* so that reading it gives the same */

void script_formula_of(Script *s, const Value *v, StrBuf *out);        /* how it was got, or only it when it depends on nothing */
void script_touch(Script *s);           /* something changed: variables are worked out again */
bool script_gone(const Script *s);      /* did it fail because a thing is not there any more? */
void script_forgive(Script *s);         /* as if what failed had not been asked */
/* A variable that the host has from now on, whether or not anything follows it; and one that is gone:
   those that followed it stay with what it was. */
bool script_keep(Script *s, const char *name, Value v);
bool script_forget(Script *s, const char *name);
/* What the argument with that label is, or NULL; and how many there are before the first one that has a label. */
const Value *script_labelled(const Value *arg, int n, const char *label);
int script_plain(const Value *arg, int n);

/* Goes through a formula, and `to` writes what goes in the place of each @ and its id. False once it returns false. */
bool script_rename(const char *text, bool (*to)(u32 id, void *user, StrBuf *out), void *user, StrBuf *out);

#endif
