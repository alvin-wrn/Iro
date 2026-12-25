/* The project for the programs: `doc` and all that is in it. All of this runs inside of a
   PaintJob or of paint_after, and changes the project with the same edits as the interface.

     host.c    what each name is, and the formulas of the project
     follow.c  which of them have to be worked out again
     props.c   the properties of each thing
     looks.c   what the composition measures
     make.c    what can be done: making things, and the tools */
#ifndef IRO_SCRIPT_HOST_H
#define IRO_SCRIPT_HOST_H

#include "doc/edit.h"
#include "doc/paint.h"
#include "script/script.h"

typedef struct {
    bool dirty, settling;               /* any formula may say something else now; and they are being worked out */
    bool lenient;                       /* a formula that fails is left alone */
    Project *seen;                      /* as it was when they were looked at */
    u8 *state, *tries;                  /* of each one */
    int states;
    Project *looked;                    /* looks.c: the last one that was measured, and what came out */
    int looked_at;
    struct Study *study;
    VEC(char *) after;                  /* commands of the interface for when it ends */
} Host;

/* Runs on the paint thread, or alone. */
bool host_run(ScriptEnv *env, Host *h, const char *text, StrBuf *out, ScriptError *e, const volatile bool *stop);
void host_free(Host *h);
bool host_follow(void);                 /* for paint_after */

/* A formula as somebody would write it: doc.width, and not @12.width. */
void host_show(const Project *p, const char *formula, StrBuf *out);
/* n when dn stands for that relation; or 0. */
int host_dimension(const Project *p, u32 id);
/* A thing, in the same way; false when it is not there. */
bool host_name(const Project *p, u32 id, StrBuf *out);
/* The names of the properties of the thing that can have a formula, separated by spaces. */
const char *host_properties(const Project *p, u32 id);

/* ---- among its files ---- */

typedef enum { T_NOTHING, T_PROJECT, T_CANVAS, T_LAYER, T_GUIDE, T_GROUP, T_RELATION, T_EFFECT, T_LETTER, T_NODE,
               T_CANVASES, T_LAYERS, T_GUIDES, T_GROUPS, T_RELATIONS, T_EFFECTS, T_LETTERS, T_NODES,
               T_WEIGHT, T_LINES, T_COLORS } ThingKind;            /* what is measured of a canvas */

/* Where it is in the project as it is now. */
typedef struct { ThingKind kind; const Project *p; const Canvas *c; const Layer *l; const Guide *g; const Relation *r; const Group *group; const Fx *fx; const Form *form; const FormNode *node; int canvas, at, of; } Spot;
bool host_find(const Project *p, u32 id, Spot *o);
bool host_spot(Script *s, Thing t, Spot *o);            /* or it says that it is gone */
static inline Host *host_of(Script *s) { return script_user(s); }

bool host_edit(Script *s, Edit e, bool whole);          /* takes what it holds. canvas and layer are of who calls */
/* Of a formula: not looked at since something of it changed; being worked out; right; and its thing is no more. */
enum { NOT_YET, NOW_, DONE, GONE };
void host_note(Host *h);                /* follow.c: which ones have to be looked at again */
bool host_settle(Script *s);
bool host_first(Script *s, u32 id, const char *prop);   /* what that depends on, before looking at it */

bool prop_get(Script *s, Thing t, const char *name, Value *out);        /* false, and nothing said: there is none */
bool prop_set(Script *s, Thing t, const char *name, const Value *v);
bool look_get(Script *s, Thing t, const char *name, Value *out);        /* of T_WEIGHT, T_LINES and T_COLORS */
void looks_forget(Host *h);
bool is_color(Script *s, const Value *v, const char *what, u32 *out);
int which_of(Script *s, const Value *v, const char *const *ids, int n, const char *what);       /* -1, and it has said it */
bool points_of(Script *s, const Value *v, int least, double (**pt)[3], int *n);         /* [[x, y], ...], in the arena; the third is 1 when there is none */
extern const char *const guide_words[];
extern const char *const align_words[TEXT_ALIGNS];

bool make_is(const char *name);
const char *make_verbs(int kind);       /* with spaces around */
bool make_call(Script *s, const Thing *on, const char *name, const Value *arg, int n, Value *out);

#endif
