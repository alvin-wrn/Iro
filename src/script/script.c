#include "script/script.h"
#include "script/builtin.h"

#define DEEPEST 300

struct Script {
    const ScriptHost *host;
    ScriptEnv *env;                     /* NULL: only a formula */
    Arena *arena;
    StrBuf *out;
    ScriptError *e;
    const volatile bool *stop;
    const Expr *where;
    bool failed;
    int deep;
    u32 when;                           /* one more each time something is given a value */
};

void *script_user(Script *s) { return s->host->user; }
const ScriptHost *script_host(Script *s) { return s->host; }
Arena *script_arena(Script *s) { return s->arena; }
bool script_failed(const Script *s) { return s->failed; }
bool script_gone(const Script *s) { return s->failed && !strcmp(s->e->why, "script.gone"); }
void script_forgive(Script *s) { s->failed = false; }
void script_touch(Script *s) { s->when++; }

int script_plain(const Value *arg, int n)
{
    int i = 0;
    while (i < n && !arg[i].label) i++;
    return i;
}

const Value *script_labelled(const Value *arg, int n, const char *label)
{
    for (int i = 0; i < n; i++) if (arg[i].label && !strcmp(arg[i].label, label)) return &arg[i];
    return NULL;
}

static void place(Script *s)
{
    s->e->line = s->where ? s->where->line : 1;
    s->e->col = s->where ? s->where->col : 1;
}

bool script_fail(Script *s, const char *why, const char *what)
{
    if (s->failed) return false;
    s->failed = true;
    place(s);
    str_copy(s->e->why, sizeof s->e->why, why);
    str_copy(s->e->what, sizeof s->e->what, what);
    return false;
}

/* ---- as text ---- */

static void say_number(double n, StrBuf *o, bool exact)
{
    char t[40];
    if (n == 0) n = 0;                  /* not -0 */
    if (!exact) snprintf(t, sizeof t, "%.10g", n);
    else for (int k = 15; k <= 17; k++) { snprintf(t, sizeof t, "%.*g", k, n); if (strtod(t, NULL) == n) break; }
    sb_puts(o, t);
}

static void say(Script *s, const Value *v, StrBuf *o, int deep)
{
    switch (v->kind) {
    case V_NONE: sb_puts(o, "none"); break;
    case V_BOOL: sb_puts(o, v->as.on ? "true" : "false"); break;
    case V_NUMBER: say_number(v->as.n, o, false); break;
    case V_TEXT: sb_puts(o, v->as.s); break;
    case V_COLOR: sb_printf(o, "#%06x", v->as.color & 0xFFFFFF); break;
    case V_RANGE:
        say_number(v->as.range.from, o, false);
        sb_puts(o, " ... ");
        say_number(v->as.range.to, o, false);
        if (fabs(v->as.range.by) != 1) { sb_puts(o, " by "); say_number(v->as.range.by, o, false); }
        break;
    case V_LIST:
        sb_puts(o, "[");
        for (int i = 0; i < v->as.list->n; i++) {
            if (i) sb_puts(o, ", ");
            if (i == 100 || deep > 5) { sb_puts(o, "..."); break; }
            say(s, &v->as.list->v[i], o, deep + 1);
        }
        sb_puts(o, "]");
        break;
    case V_THING: s->host->say(s, v->as.thing, o); break;
    case V_FUNCTION: sb_printf(o, "%s()", v->as.name); break;
    }
}

void script_say(Script *s, const Value *v, StrBuf *o) { say(s, v, o, 0); }

static void quote(const char *t, char q, StrBuf *o)
{
    for (; *t; t++) {
        if (*t == '\n') sb_puts(o, "\\n");
        else if (*t == '\t') sb_puts(o, "\\t");
        else { if (*t == q || *t == '\\' || (q == '`' && *t == '$')) sb_puts(o, "\\"); sb_add(o, t, 1); }
    }
}

static int binds(const Expr *n)
{
    switch (n->kind) {
    case N_OR: return 1;
    case N_AND: return 2;
    case N_NOT: return 3;
    case N_RANGE: return 5;
    case N_BINARY: return n->op == '+' || n->op == '-' ? 6 : n->op == '*' || n->op == '/' || n->op == '%' ? 7 : n->op == '^' ? 9 : 4;
    case N_MINUS: return 8;
    case N_VALUE: return n->v.kind == V_NUMBER && n->v.as.n < 0 ? 8 : 10;
    default: return 10;
    }
}

static void write_node(const Expr *n, StrBuf *o, int least)
{
    bool wrap = binds(n) < least;
    if (wrap) sb_puts(o, "(");
    switch (n->kind) {
    case N_VALUE:
        if (n->v.kind == V_TEXT) { sb_puts(o, "\""); quote(n->v.as.s, '"', o); sb_puts(o, "\""); }
        else if (n->v.kind == V_NUMBER) say_number(n->v.as.n, o, true);
        else if (n->v.kind == V_COLOR) sb_printf(o, "#%06x", n->v.as.color & 0xFFFFFF);
        else sb_puts(o, n->v.kind == V_BOOL ? n->v.as.on ? "true" : "false" : "none");
        break;
    case N_REF: sb_printf(o, "@%u", (u32)n->v.as.n); break;
    case N_NAME: sb_puts(o, n->s); break;
    case N_LIST: case N_CALL:
        if (n->kind == N_CALL) write_node(n->a, o, 10);
        sb_puts(o, n->kind == N_CALL ? "(" : "[");
        for (int i = 0; i < n->kids; i++) { if (i) sb_puts(o, ", "); write_node(n->kid[i], o, 0); }
        sb_puts(o, n->kind == N_CALL ? ")" : "]");
        break;
    case N_TEMPLATE:
        sb_puts(o, "`");
        for (int i = 0; i < n->kids; i++) {
            const Expr *k = n->kid[i];
            if (k->kind == N_VALUE && k->v.kind == V_TEXT) { quote(k->v.as.s, '`', o); continue; }
            sb_puts(o, "${");
            write_node(k, o, 0);
            sb_puts(o, "}");
        }
        sb_puts(o, "`");
        break;
    case N_MEMBER: write_node(n->a, o, 10); sb_printf(o, ".%s", n->s); break;
    case N_INDEX: write_node(n->a, o, 10); sb_puts(o, "["); write_node(n->b, o, 0); sb_puts(o, "]"); break;
    case N_NOW: write_node(n->a, o, 10); sb_puts(o, "!"); break;
    case N_NOT: sb_puts(o, "not "); write_node(n->a, o, 4); break;
    case N_MINUS: sb_puts(o, "-"); write_node(n->a, o, 9); break;
    case N_RANGE:
        write_node(n->a, o, 6);
        sb_puts(o, " ... ");
        write_node(n->b, o, 6);
        if (n->c) { sb_puts(o, " by "); write_node(n->c, o, 6); }
        break;
    case N_BINARY: {
        int b = binds(n);
        write_node(n->a, o, n->op == '^' ? 10 : b);
        if (n->op < 256) sb_printf(o, " %c ", n->op); else sb_puts(o, n->op == OP_EQUAL ? " == " : n->op == OP_OTHER ? " != " : n->op == OP_LEAST ? " >= " : " <= ");
        write_node(n->b, o, n->op == '^' ? 8 : b + 1);
        break;
    }
    case N_AND: case N_OR: write_node(n->a, o, binds(n)); sb_puts(o, n->kind == N_AND ? " and " : " or "); write_node(n->b, o, binds(n) + 1); break;
    default: break;                     /* the others have no value */
    }
    if (wrap) sb_puts(o, ")");
}

void script_write(const Expr *n, StrBuf *o) { write_node(n, o, 0); }

bool script_rename(const char *t, bool (*to)(u32, void *, StrBuf *), void *user, StrBuf *o)
{
    char in = 0;                        /* what quote it is inside of; formulas are written here, so a ${ is never in one of the others */
    int open = 0;
    bool all = true;
    for (; *t; t++) {
        if (*t == '\\' && t[1] && in) { sb_add(o, t++, 2); continue; }
        if (in == '`' && *t == '$' && t[1] == '{') { open = 1; in = 0; sb_add(o, t++, 2); continue; }
        if (!in && open && *t == '}' && !--open) in = '`';
        else if (in) { if (*t == in) in = 0; }
        else if (*t == '"' || *t == '\'' || *t == '`') in = *t;
        else if (*t == '@') {
            u32 id = 0;
            while (t[1] >= '0' && t[1] <= '9') id = id * 10 + (u32)(*++t - '0');
            all &= to(id, user, o);
            continue;
        }
        sb_add(o, t, 1);
    }
    return all;
}

/* ---- kinds ---- */

bool script_number(Script *s, const Value *v, const char *what, double *out)
{
    if (v->kind != V_NUMBER) return script_fail(s, "script.need.number", what);
    *out = v->as.n;
    return true;
}

bool script_text(Script *s, const Value *v, const char *what, const char **out)
{
    if (v->kind == V_TEXT) { *out = v->as.s; return true; }
    if (v->kind != V_NUMBER && v->kind != V_BOOL && v->kind != V_COLOR) return script_fail(s, "script.need.text", what);
    StrBuf t = { 0 };
    script_say(s, v, &t);
    *out = v_text(s->arena, t.s).as.s;
    sb_free(&t);
    return true;
}

/* ---- where values come from ---- */

static Expr *made(Script *s, NodeKind kind)
{
    Expr *n = arena_alloc(s->arena, sizeof *n);
    memset(n, 0, sizeof *n);
    n->kind = kind;
    n->line = s->where ? s->where->line : 1;
    n->col = s->where ? s->where->col : 1;
    return n;
}

/* What a name of the host is short for, as it would be written in full. */
static Expr *stood(Script *s, const char *name)
{
    const char *property = NULL;
    u32 id = s->host->stands ? s->host->stands(s, name, &property) : 0;
    if (!id) return NULL;
    Expr *of = made(s, N_REF), *n = made(s, N_MEMBER);
    of->v = v_number(id);
    n->a = of;
    n->s = property;
    return n;
}

static Expr *from(Script *s, const Value *v)
{
    if (v->live) return (Expr *)v->live;
    Expr *n;
    if (v->kind == V_LIST) {
        n = made(s, N_LIST);
        n->kids = v->as.list->n;
        n->kid = arena_alloc(s->arena, (size_t)(n->kids + 1) * sizeof *n->kid);
        for (int i = 0; i < n->kids; i++) n->kid[i] = from(s, &v->as.list->v[i]);
        return n;
    }
    if (v->kind == V_RANGE) {
        Value a = v_number(v->as.range.from), b = v_number(v->as.range.to), c = v_number(v->as.range.by);
        n = made(s, N_RANGE);
        n->a = from(s, &a);
        n->b = from(s, &b);
        n->c = from(s, &c);
        return n;
    }
    n = made(s, N_VALUE);
    n->v = *v;
    if (v->kind == V_THING) { n->kind = N_REF; n->v = v_number(v->as.thing.id); }
    if (v->kind == V_FUNCTION) { n->kind = N_NAME; n->s = v->as.name; }
    return n;
}

void script_formula_of(Script *s, const Value *v, StrBuf *o) { write_node(from(s, v), o, 0); }

static bool lives(const Value *v)
{
    if (v->kind == V_NONE || v->kind == V_THING || v->kind == V_FUNCTION) return false;
    if (v->live) return true;
    for (int i = 0; v->kind == V_LIST && i < v->as.list->n; i++) if (lives(&v->as.list->v[i])) return true;
    return false;
}

/* ---- working out ---- */

static bool eval(Script *s, const Expr *n, Value *out);

static ScriptVar *variable(Script *s, const char *name)
{
    for (int i = s->env ? s->env->var.n - 1 : -1; i >= 0; i--) if (!strcmp(s->env->var.v[i].name, name)) return &s->env->var.v[i];
    return NULL;
}

static ScriptVar *variable_of(Script *s, u32 id)
{
    for (int i = s->env ? s->env->var.n - 1 : -1; i >= 0; i--) if (s->env->var.v[i].id == id) return &s->env->var.v[i];
    return NULL;
}

static ScriptVar *born(Script *s, const char *name)
{
    static u32 last;
    vec_push(&s->env->var, ((ScriptVar){ .name = mem_strdup(name), .id = s->host->new_id ? s->host->new_id(s) : ++last, .when = 0 }));
    return &s->env->var.v[s->env->var.n - 1];
}

static bool ref(Script *s, u32 id, Value *out)
{
    if (out->kind != V_THING && out->kind != V_FUNCTION && out->kind != V_NONE) { Expr *n = made(s, N_REF); n->v = v_number(id); out->live = n; }
    return true;
}

/* As it is now: what it was made from may have changed. When that is gone, it is what it was. */
static bool read_variable(Script *s, u32 id, Value *out)
{
    ScriptVar *v = variable_of(s, id);
    if (v->fixed || !lives(&v->v) || v->when == s->when) { *out = v->v; if (v->fixed) return true; return ref(s, id, out); }
    if (v->busy) return script_fail(s, "script.cycle", v->name);
    v->busy = true;
    ScriptError was = *s->e;
    const Expr *where = s->where, *live = v->v.live;
    u32 when = s->when;
    bool failed = !eval(s, live, out);
    v = variable_of(s, id);
    v->busy = false;
    s->where = where;
    if (failed && !strcmp(s->e->why, "script.cycle")) { place(s); return false; }
    if (failed) { s->failed = false; *s->e = was; *out = v->v; }
    else { v->v = *out; v->v.live = live; }
    v->when = when;
    return ref(s, id, out);
}

static bool get(Script *s, const Value *on, const char *name, Value *out)
{
    if (on->kind != V_THING) {
        if (!builtin_get(s, on, name, out)) return false;
        if (lives(on)) { Expr *n = made(s, N_MEMBER); n->a = from(s, on); n->s = name; out->live = n; }
        return true;
    }
    if (!s->host->get(s, on->as.thing, name, out)) return script_fail(s, "script.property", name);
    if (out->kind == V_FUNCTION || (out->kind == V_THING && !out->as.thing.sub)) return true;
    Expr *n = made(s, N_MEMBER);
    n->a = from(s, on);
    n->s = name;
    out->live = n;
    return true;
}

static bool whole(Script *s, const Value *i, double count, int *at)
{
    double k;
    if (!script_number(s, i, "[]", &k)) return false;
    if (k < 0) k += count;              /* -1 is the last one */
    if (k != floor(k) || k < 0 || k >= count) { StrBuf t = { 0 }; script_say(s, i, &t); script_fail(s, "script.index", t.s); sb_free(&t); return false; }
    *at = (int)k;
    return true;
}

static bool pick(Script *s, const Value *on, const Value *i, Value *out)
{
    int k;
    if (on->kind == V_THING) return s->host->at(s, on->as.thing, i, out) || script_fail(s, "script.index", "");
    if (on->kind == V_LIST) { if (!whole(s, i, on->as.list->n, &k)) return false; *out = on->as.list->v[k]; }
    else if (on->kind == V_RANGE) { if (!whole(s, i, range_count(on), &k)) return false; *out = v_number(range_at(on, k)); }
    else return script_fail(s, "script.not.list", "");
    if (lives(i) || on->live) { Expr *n = made(s, N_INDEX); n->a = from(s, on); n->b = from(s, i); out->live = n; }
    return true;
}

static bool assign(Script *s, const Expr *to, Value v);
static Value list_again(Script *s, const Value *l);

static bool call(Script *s, const Expr *n, Value *out)
{
    Value on = v_none(), f, *arg = arena_alloc(s->arena, (size_t)(n->kids + 1) * sizeof *arg);
    const Expr *who = n->a;
    if (who->kind == N_MEMBER) {
        if (!eval(s, who->a, &on)) return false;
        s->where = who;
        if (on.kind == V_LIST && !strcmp(who->s, "add")) f = (Value){ .kind = V_FUNCTION, .as.name = who->s };
        else if (!get(s, &on, who->s, &f)) return false;
    } else if (!eval(s, who, &f)) return false;
    if (f.kind != V_FUNCTION) { s->where = who; return script_fail(s, "script.not.function", who->s ? who->s : ""); }
    bool live = false;
    int plain = 0;
    for (int i = 0; i < n->kids; i++) {
        const Expr *k = n->kid[i];
        if (!eval(s, k->kind == N_LABEL ? k->a : k, &arg[i])) return false;
        arg[i].label = k->kind == N_LABEL ? k->s : NULL;
        plain += !arg[i].label;
        if (!arg[i].label && plain <= i) { s->where = k; return script_fail(s, "script.arguments", f.as.name); }
        live |= lives(&arg[i]);
    }
    s->where = who;
    *out = v_none();
    if (plain < n->kids && (on.kind != V_THING && builtin_is(f.as.name))) return script_fail(s, "script.arguments", f.as.name);
    if (on.kind == V_LIST) {
        on = list_again(s, &on);
        for (int i = 0; i < n->kids; i++) v_push(&on, arg[i]);
        NodeKind k = who->a->kind;
        return (k != N_NAME && k != N_MEMBER && k != N_INDEX) || assign(s, who->a, on);
    }
    if (on.kind == V_THING) return s->host->call(s, &on.as.thing, f.as.name, arg, n->kids, out) || script_fail(s, "script.arguments", f.as.name);
    if (!builtin_is(f.as.name)) return s->host->call(s, NULL, f.as.name, arg, n->kids, out) || script_fail(s, "script.arguments", f.as.name);
    if (!strcmp(f.as.name, "print") && s->out) {
        for (int i = 0; i < n->kids; i++) { if (i) sb_puts(s->out, " "); script_say(s, &arg[i], s->out); }
        sb_puts(s->out, "\n");
        return true;
    }
    if (!builtin_call(s, f.as.name, arg, n->kids, out)) return false;
    if (live && out->kind != V_THING) {
        Expr *k = made(s, N_CALL);
        k->a = made(s, N_NAME);
        k->a->s = f.as.name;
        k->kids = n->kids;
        k->kid = arena_alloc(s->arena, (size_t)(n->kids + 1) * sizeof *k->kid);
        for (int i = 0; i < n->kids; i++) k->kid[i] = from(s, &arg[i]);
        out->live = k;
    }
    return true;
}

static bool work_out(Script *s, const Expr *n, Value *out)
{
    Value a = v_none(), b = v_none(), c = v_none();
    switch (n->kind) {
    case N_VALUE: *out = n->v; return true;
    case N_REF: {
        u32 id = (u32)n->v.as.n;
        if (variable_of(s, id)) return read_variable(s, id, out);
        if (!s->host->find(s, id, out)) return script_fail(s, "script.gone", "");
        s->where = n;
        return ref(s, id, out);
    }
    case N_NAME: {
        ScriptVar *v = variable(s, n->s);
        if (v) return read_variable(s, v->id, out);
        if (!strcmp(n->s, "pi")) { *out = v_number(3.14159265358979323846); return true; }
        if (builtin_is(n->s)) { *out = (Value){ .kind = V_FUNCTION, .as.name = n->s }; return true; }
        if (stood(s, n->s)) return eval(s, stood(s, n->s), out);
        return s->host->name(s, n->s, out) || script_fail(s, "script.unknown", n->s);
    }
    case N_LIST:
        *out = v_list(s->arena);
        for (int i = 0; i < n->kids; i++) { if (!eval(s, n->kid[i], &a)) return false; v_push(out, a); }
        return true;
    case N_TEMPLATE: {
        StrBuf t = { 0 };
        bool live = false;
        Expr *k = made(s, N_TEMPLATE);
        k->kids = n->kids;
        k->kid = arena_alloc(s->arena, (size_t)(n->kids + 1) * sizeof *k->kid);
        for (int i = 0; i < n->kids; i++) {
            if (!eval(s, n->kid[i], &a)) { sb_free(&t); return false; }
            size_t from_ = t.n;
            script_say(s, &a, &t);
            live |= lives(&a);
            if (!lives(&a)) a = v_text(s->arena, t.n > from_ ? t.s + from_ : "");
            k->kid[i] = from(s, &a);
        }
        *out = v_text(s->arena, t.n ? t.s : "");
        sb_free(&t);
        if (live) out->live = k;
        return true;
    }
    case N_MEMBER: if (!eval(s, n->a, &a)) return false; s->where = n; return get(s, &a, n->s, out);
    case N_INDEX: if (!eval(s, n->a, &a) || !eval(s, n->b, &b)) return false; s->where = n; return pick(s, &a, &b, out);
    case N_CALL: return call(s, n, out);
    case N_NOW: if (!eval(s, n->a, out)) return false; if (out->kind != V_THING) *out = v_copy(s->arena, *out); if (out->kind != V_THING) out->live = NULL; return true;
    case N_NOT: if (!eval(s, n->a, &a)) return false; *out = v_bool(!v_true(&a)); break;
    case N_MINUS: if (!eval(s, n->a, &a)) return false; s->where = n; if (!script_number(s, &a, "-", &b.as.n)) return false; *out = v_number(-b.as.n); break;
    case N_BINARY: if (!eval(s, n->a, &a) || !eval(s, n->b, &b)) return false; s->where = n; if (!builtin_operate(s, n->op, &a, &b, out)) return false; break;
    case N_AND: case N_OR:
        if (!eval(s, n->a, &a)) return false;
        if (!lives(&a) && v_true(&a) == (n->kind == N_OR)) { *out = a; return true; }
        if (!eval(s, n->b, &b)) return false;
        *out = v_true(&a) == (n->kind == N_OR) ? a : b;
        out->live = NULL;
        break;
    case N_RANGE:
        if (!eval(s, n->a, &a) || !eval(s, n->b, &b) || (n->c && !eval(s, n->c, &c))) return false;
        s->where = n;
        out->kind = V_RANGE;
        out->live = NULL;
        if (!script_number(s, &a, "...", &out->as.range.from) || !script_number(s, &b, "...", &out->as.range.to)) return false;
        out->as.range.by = out->as.range.to < out->as.range.from ? -1 : 1;
        if (n->c) {
            if (!script_number(s, &c, "by", &out->as.range.by)) return false;
            if (!out->as.range.by) return script_fail(s, "script.zero", "");
            if (out->as.range.to < out->as.range.from) out->as.range.by = -fabs(out->as.range.by);
        }
        break;
    default: return script_fail(s, "script.unexpected", "");
    }
    if (out->kind != V_THING && (lives(&a) || lives(&b) || lives(&c))) {
        Expr *k = made(s, n->kind);
        k->op = n->op;
        k->a = from(s, &a);
        if (n->b) k->b = from(s, &b);
        if (n->c) k->c = from(s, &c);
        out->live = k;
    }
    return true;
}

static bool eval(Script *s, const Expr *n, Value *out)
{
    *out = v_none();
    s->where = n;
    if (++s->deep > DEEPEST) { s->deep--; return script_fail(s, "script.deep", ""); }
    bool ok = work_out(s, n, out) && !s->failed;
    s->deep--;
    return ok;
}

/* ---- giving values ---- */

/* A formula again, with another in the place of that variable. */
typedef struct { u32 id; const Expr *by; } Instead;
static Expr *instead(Script *s, const Expr *n, const Instead *w)
{
    if (!n) return NULL;
    if (n->kind == N_REF && (u32)n->v.as.n == w->id) return (Expr *)w->by;
    Expr *c = made(s, n->kind);
    *c = *n;
    c->a = instead(s, n->a, w);
    c->b = instead(s, n->b, w);
    c->c = instead(s, n->c, w);
    c->kid = arena_alloc(s->arena, (size_t)(n->kids + 1) * sizeof *c->kid);
    for (int i = 0; i < n->kids; i++) c->kid[i] = instead(s, n->kid[i], w);
    return c;
}

static bool speaks(const Expr *n, u32 id)
{
    if (!n) return false;
    if (n->kind == N_REF) return (u32)n->v.as.n == id;
    if (speaks(n->a, id) || speaks(n->b, id) || speaks(n->c, id)) return true;
    for (int i = 0; i < n->kids; i++) if (speaks(n->kid[i], id)) return true;
    return false;
}

/* The variables in it are followed by something. */
static void mark(Script *s, const Expr *n)
{
    if (!n) return;
    if (n->kind == N_REF) { ScriptVar *v = variable_of(s, (u32)n->v.as.n); if (v) v->used = true; }
    mark(s, n->a);
    mark(s, n->b);
    mark(s, n->c);
    for (int i = 0; i < n->kids; i++) mark(s, n->kid[i]);
}

/* What a property was until now: its formula, or its value. */
static const Expr *before(Script *s, Thing t, const char *name)
{
    const char *had = s->host->formula ? s->host->formula(s, t, name) : NULL;
    ScriptError e;
    const Expr *old = had ? script_parse_value(s->arena, had, &e) : NULL;
    if (old) return old;
    Value v = v_none();
    s->host->get(s, t, name, &v);
    v.live = NULL;
    return from(s, &v);
}

/* Things, and not what is worked out with them. */
static bool constant(const Expr *n)
{
    if (!n) return true;
    if (n->kind == N_REF) return false;
    if (!constant(n->a) || !constant(n->b) || !constant(n->c)) return false;
    for (int i = 0; i < n->kids; i++) if (!constant(n->kid[i])) return false;
    return true;
}

bool script_set(Script *s, Thing t, const char *name, Value v)
{
    const Expr *live = lives(&v) || (v.kind == V_THING && s->host->follows && s->host->follows(name)) ? from(s, &v) : NULL;
    StrBuf f = { 0 };
    s->when++;
    if (live && !constant(live)) { mark(s, live); script_write(live, &f); }
    bool ok = s->host->set(s, t, name, &v, f.n ? f.s : NULL);
    s->when++;
    sb_free(&f);
    return ok || script_fail(s, "script.property", name);
}

/* What is written there: its formula, or its value. */
static const Expr *written(Script *s, const Expr *to, const Value *on, const Value *is)
{
    if (to->kind == N_NAME) {
        ScriptVar *v = variable(s, to->s);
        if (v) return from(s, &v->v);
    }
    if (to->kind == N_MEMBER && on->kind == V_THING) return before(s, on->as.thing, to->s);
    return from(s, is);
}

/* A list is never changed: another one, of the same things, goes to where it was. */
static Value list_again(Script *s, const Value *l)
{
    Value n = v_list(s->arena);
    for (int i = 0; i < l->as.list->n; i++) v_push(&n, l->as.list->v[i]);
    return n;
}

static bool assign(Script *s, const Expr *to, Value v)
{
    Value on, i;
    int k;
    if (to->kind == N_NAME) {
        if (builtin_is(to->s) || !strcmp(to->s, "doc") || !strcmp(to->s, "pi")) { s->where = to; return script_fail(s, "script.reserved", to->s); }
        ScriptVar *k_ = variable(s, to->s);
        if (!k_ && stood(s, to->s)) { s->where = to; return assign(s, stood(s, to->s), v); }
        if (k_ && k_->fixed) k_ = NULL;             /* the one of an `each` is not for changing: from here on it is another one */
        u32 id = k_ ? k_->id : born(s, to->s)->id;
        if (lives(&v)) {
            const Expr *live = from(s, &v);
            v.live = constant(live) ? NULL : live;
        } else if (v.kind != V_THING) v.live = NULL;
        mark(s, v.live);
        s->when++;
        ScriptVar *d = variable_of(s, id);
        d->v = v;
        d->when = 0;
        Value now;
        return !v.live || read_variable(s, id, &now);           /* where it goes around, it fails here */
    }
    if (!eval(s, to->a, &on)) return false;
    if (to->kind == N_MEMBER) {
        s->where = to;
        if (on.kind == V_THING) return script_set(s, on.as.thing, to->s, v);
        if (on.kind != V_COLOR) return script_fail(s, on.kind == V_NONE ? "script.nothing" : "script.property", to->s);
        /* a part of a colour: the rest of it still comes from where it came */
        u32 c = on.as.color;
        if (!builtin_color_set(s, &c, to->s, &v)) return false;
        Value whole_ = v_color(c), part = v_text(s->arena, to->s), owner = v_none();
        if (to->a->kind == N_MEMBER && !eval(s, to->a->a, &owner)) return false;
        const Expr *was = written(s, to->a, &owner, &on);
        if (s->failed) return false;
        while (was->kind == N_CALL && was->kids == 3 && !strcmp(was->a->s, "recolor") && was->kid[1]->kind == N_VALUE && !strcmp(was->kid[1]->v.as.s, to->s)) was = was->kid[0];
        if (!constant(was) || lives(&v)) {
            Expr *n = made(s, N_CALL);
            n->a = made(s, N_NAME);
            n->a->s = "recolor";
            n->kids = 3;
            n->kid = arena_alloc(s->arena, 3 * sizeof *n->kid);
            n->kid[0] = (Expr *)was;
            n->kid[1] = from(s, &part);
            n->kid[2] = from(s, &v);
            whole_.live = n;
        }
        return assign(s, to->a, whole_);
    }
    if (!eval(s, to->b, &i)) return false;
    s->where = to;
    if (on.kind == V_THING) return s->host->put(s, on.as.thing, &i, &v) || script_fail(s, "script.index", "");
    if (on.kind != V_LIST) return script_fail(s, "script.not.list", "");
    on = list_again(s, &on);
    if (i.kind == V_NUMBER && i.as.n == on.as.list->n) v_push(&on, v);         /* right after the last one */
    else if (!whole(s, &i, on.as.list->n, &k)) return false;
    else on.as.list->v[k] = v;
    return assign(s, to->a, on);
}

/* ---- what is done ---- */

static bool run(Script *s, const Expr *n, Value *last);

/* Those that follow that one have, from now on, what it was made from. */
static void stay(Script *s, const ScriptVar *v)
{
    if (!v->used && !v->shared) return;
    if (v->v.kind == V_THING || v->v.kind == V_NONE || v->fixed) return;
    const u32 id = v->id;
    Instead w = { id, from(s, &v->v) };
    for (int i = 0; i < s->env->var.n; i++) {
        Value *o = &s->env->var.v[i].v;
        if (s->env->var.v[i].id != id && o->live && speaks(o->live, id)) o->live = instead(s, o->live, &w);
    }
    if (s->host->uses && s->host->uses(s, id)) {
        StrBuf f = { 0 };
        script_write(w.by, &f);
        s->host->replace(s, id, f.s);
        sb_free(&f);
    }
    mark(s, w.by);
}

/* Those born in this turn end here. */
static void leave(Script *s, int first_)
{
    while (s->env->var.n > first_) {
        ScriptVar v = s->env->var.v[--s->env->var.n];
        stay(s, &v);
        mem_free(v.name);
    }
}

static bool step(Script *s, const Expr *n, const char *name, Value v)
{
    int first_ = s->env->var.n;
    if (v.kind != V_THING) { v = v_copy(s->arena, v); v.live = NULL; }          /* in each turn it is what it is then */
    born(s, name);
    ScriptVar *k = &s->env->var.v[first_];
    k->v = v;
    k->fixed = true;
    s->when++;
    bool ok = run(s, n, NULL);
    leave(s, first_);
    s->when++;
    return ok;
}

static bool each(Script *s, const Expr *n)
{
    Value v;
    ScriptVar *k = variable(s, n->s);
    if (n->a) { if (!eval(s, n->a, &v)) return false; }
    else if (!k) { s->where = n; return script_fail(s, "script.unknown", n->s); }
    else if (!read_variable(s, k->id, &v)) return false;
    s->where = n;
    if (v.kind == V_RANGE) {
        double count = range_count(&v);
        for (double i = 0; i < count; i++) if (!step(s, n->b, n->s, v_number(range_at(&v, i)))) return false;
    } else if (v.kind == V_LIST || v.kind == V_THING) {
        double count = v.kind == V_LIST ? v.as.list->n : s->host->count(s, v.as.thing);
        if (count < 0) return script_fail(s, "script.not.list", "");
        /* those there are now, whatever is done to them */
        Value *all = arena_alloc(s->arena, (size_t)(count + 1) * sizeof *all);
        for (int i = 0; i < (int)count; i++) { Value at = v_number(i); if (!pick(s, &v, &at, &all[i])) return false; }
        for (int i = 0; i < (int)count; i++) if (!step(s, n->b, n->s, all[i])) return false;
    } else return script_fail(s, "script.not.list", "");
    return true;
}

static bool run(Script *s, const Expr *n, Value *last)
{
    Value v = v_none();
    if (last) *last = v_none();
    if (s->stop && *s->stop) { s->where = n; return script_fail(s, "script.stopped", ""); }
    switch (n->kind) {
    case N_BLOCK:
        for (int i = 0; i < n->kids; i++) if (!run(s, n->kid[i], i + 1 == n->kids ? last : NULL)) return false;
        return true;
    case N_IF:
        if (!eval(s, n->a, &v)) return false;
        return v_true(&v) ? run(s, n->b, NULL) : !n->c || run(s, n->c, NULL);
    case N_EACH: return each(s, n);
    case N_ASSIGN: {
        /* all that is at the left gets the same, the nearest first */
        const Expr *to[64];
        int k = 0;
        const Expr *a = n;
        for (; a->kind == N_ASSIGN; a = a->b) {
            if (k == COUNT(to)) { s->where = a; return script_fail(s, "script.deep", ""); }
            to[k++] = a;
        }
        if (!eval(s, a, &v)) return false;
        while (k--) {
            if (!assign(s, to[k]->a, v)) return false;
        }
        return true;
    }
    default:
        if (!eval(s, n, &v)) return false;
        if (last) *last = v;
        return true;
    }
}

void script_env_free(ScriptEnv *env)
{
    for (int i = 0; i < env->var.n; i++) mem_free(env->var.v[i].name);
    vec_free(&env->var);
    arena_free(&env->arena);
}

static void forget_variable(ScriptEnv *env, int i) { mem_free(env->var.v[i].name); vec_remove(&env->var, i); }

/* Those of the host are as it says: it may be another one, or something was undone. */
static void bring(Script *s)
{
    u32 id;
    const char *name, *formula;
    /* one that was marked stays so: it may be followed by a formula that was undone and comes back */
    for (int i = 0; i < s->env->var.n; i++) s->env->var.v[i].shared = false;
    for (int i = 0; s->host->shared && s->host->shared(s, i, &id, &name, &formula); i++) {
        ScriptVar *v = variable_of(s, id), *other = variable(s, name);
        ScriptError e;
        const Expr *n = script_parse_value(s->arena, formula, &e);
        if (!n) continue;
        if (other && other != v) { forget_variable(s->env, (int)(other - s->env->var.v)); v = variable_of(s, id); }
        if (!v) { vec_push(&s->env->var, ((ScriptVar){ .name = mem_strdup(name), .id = id })); v = &s->env->var.v[s->env->var.n - 1]; }
        v->shared = true;
        v->when = 0;
        if (constant(n) && eval(s, n, &v->v)) v->v.live = NULL;
        else v->v = (Value){ .kind = V_NUMBER, .live = n };             /* worked out when it is asked for */
        s->failed = false;
    }
}

/* And after it, those that something of the host follows become its own. */
static void give(Script *s)
{
    if (!s->host->share) return;
    for (bool more = true; more;) {
        more = false;
        for (int i = 0; i < s->env->var.n; i++) {
            ScriptVar *v = &s->env->var.v[i];
            if (v->shared || v->v.kind == V_THING || v->v.kind == V_NONE) continue;
            bool needed = s->host->uses(s, v->id);
            for (int k = 0; k < s->env->var.n && !needed; k++) needed = s->env->var.v[k].shared && speaks(s->env->var.v[k].v.live, v->id);
            more |= v->shared = needed;
        }
    }
    for (int i = 0; i < s->env->var.n; i++) {
        ScriptVar *v = &s->env->var.v[i];
        if (!v->shared || v->v.kind == V_THING || v->v.kind == V_NONE) continue;
        StrBuf f = { 0 };
        script_write(from(s, &v->v), &f);
        s->host->share(s, v->id, v->name, f.s);
        sb_free(&f);
    }
}

bool script_run(ScriptEnv *env, const ScriptHost *host, const char *text, StrBuf *out, ScriptError *e, const volatile bool *stop)
{
    Arena a = { 0 };
    const Expr *n = script_parse(&a, text, e);
    if (!n) { arena_free(&a); return false; }
    /* as they were, for when it fails */
    ScriptEnv was = { 0 };
    for (int i = 0; i < env->var.n; i++) { ScriptVar v = env->var.v[i]; v.name = mem_strdup(v.name); v.v = v_copy(&was.arena, v.v); vec_push(&was.var, v); }
    Script s = { .host = host, .env = env, .arena = &a, .out = out, .e = e, .stop = stop, .when = 1 };
    Value last;
    bring(&s);
    s.when++;
    s.where = NULL;
    bool ok = run(&s, n, &last);
    if (ok) {
        give(&s);
        s.where = n->kids ? n->kid[n->kids - 1] : n;
        ok = !host->end || host->end(&s);
    }
    if (ok) script_env_free(&was);
    else { script_env_free(env); *env = was; arena_free(&a); return false; }
    if (last.kind != V_NONE) { script_say(&s, &last, out); sb_puts(out, "\n"); }
    /* the variables stay, and nothing else of what it made */
    Arena keep = { 0 };
    for (int i = 0; i < env->var.n; i++) env->var.v[i].v = v_copy(&keep, env->var.v[i].v);
    arena_free(&env->arena);
    arena_free(&a);
    env->arena = keep;
    return true;
}

bool script_keep(Script *s, const char *name, Value v)
{
    const Expr *where = s->where;
    Expr to = { .kind = N_NAME, .line = where ? where->line : 1, .col = where ? where->col : 1, .s = name };
    v.label = NULL;
    if (!s->env || !assign(s, &to, v)) return s->env ? false : script_fail(s, "script.unexpected", name);
    s->where = where;
    variable(s, name)->shared = true;
    return true;
}

static void stay(Script *s, const ScriptVar *v);

bool script_forget(Script *s, const char *name)
{
    ScriptVar *v = s->env ? variable(s, name) : NULL;
    Value now;
    if (!v || v->fixed) return script_fail(s, "script.unknown", name);
    if (!read_variable(s, v->id, &now)) return false;
    const ScriptVar was = *variable(s, name);
    v = variable(s, name);
    v->v.live = was.v.live;
    stay(s, v);
    if (was.shared) s->host->share(s, was.id, name, NULL);
    forget_variable(s->env, (int)(variable_of(s, was.id) - s->env->var.v));
    s->when++;
    return true;
}

bool script_formula(Script *s, const char *text, Value *out)
{
    const Expr *where = s->where, *n = script_parse_value(s->arena, text, s->e);
    bool ok = n && eval(s, n, out);
    s->where = where;
    if (!ok) { s->failed = true; place(s); }
    return ok;
}

bool script_value(const ScriptHost *host, Arena *a, const char *text, Value *out, ScriptError *e)
{
    const Expr *n = script_parse_value(a, text, e);
    Script s = { .host = host, .arena = a, .e = e, .when = 1 };
    return n && eval(&s, n, out);
}

bool script_with(const ScriptHost *host, bool (*fn)(Script *), ScriptError *e)
{
    Arena a = { 0 };
    Script s = { .host = host, .arena = &a, .e = e, .when = 1 };
    bool ok = fn(&s) && !s.failed;
    arena_free(&a);
    return ok;
}
