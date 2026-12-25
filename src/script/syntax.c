#include "script/syntax.h"
#include "core/str.h"

typedef enum { T_END, T_LINE, T_IN, T_OUT, T_NUMBER, T_PERCENT, T_TEXT, T_TEMPLATE, T_COLOR, T_REF, T_NAME, T_SIGN } TokenKind;
typedef struct { TokenKind kind; int line, col, sign; const char *s; int n; double num; u32 color; } Token;
enum { SIGN_RANGE = 300 };

typedef struct {
    Arena *arena;
    ScriptError *e;
    bool failed;
    VEC(Token) t;
    int at, deep;
} Parser;

#define DEEPEST 200                     /* one thing inside another, for the stack */

static void *fail_at(Parser *p, int line, int col, const char *why, const char *what, int n)
{
    if (p->failed) return NULL;
    p->failed = true;
    p->e->line = line;
    p->e->col = col;
    str_copy(p->e->why, sizeof p->e->why, why);
    char t[128];
    n = imin(n, (int)sizeof t - 1);
    memcpy(t, what, (size_t)n);
    t[n] = 0;
    str_copy(p->e->what, sizeof p->e->what, t);
    return NULL;
}

/* ---- words ---- */

static bool letter(char c) { return (u8)c >= 0x80 || c == '_' || ((c | 32) >= 'a' && (c | 32) <= 'z'); }
static bool digit(char c) { return c >= '0' && c <= '9'; }

/* After 30%, is there something that would make it a remainder? */
static bool operand(const char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    return letter(*s) || digit(*s) || *s == '(' || *s == '"' || *s == '\'' || *s == '`' || *s == '#' || (*s == '.' && digit(s[1]));
}

static bool number(const char **at, double *out)
{
    const char *s = *at;
    char b[64];
    int n = 0;
    while (digit(*s)) { if (n < 60) b[n++] = *s; s++; }
    if (*s == '.' && digit(s[1])) {
        if (n < 60) b[n++] = '.';
        for (s++; digit(*s); s++) if (n < 60) b[n++] = *s;
    }
    if ((*s | 32) == 'e' && (digit(s[1]) || ((s[1] == '-' || s[1] == '+') && digit(s[2])))) {
        if (n < 58) { b[n++] = 'e'; b[n++] = s[1]; }
        for (s += 2; digit(*s); s++) if (n < 62) b[n++] = *s;
    }
    b[n] = 0;
    *out = strtod(b, NULL);
    *at = s;
    return isfinite(*out);
}

/* To the end of what is quoted, that begins there; NULL when it has none. */
static const char *quoted(const char *s, bool lines)
{
    char q = *s++;
    for (; *s && *s != q; s++) {
        if (*s == '\n' && !lines) return NULL;
        if (*s == '\\' && s[1]) { s++; continue; }
        if (q == '`' && *s == '$' && s[1] == '{') {
            int depth = 1;
            for (s += 2; *s && depth; s++) {
                if (*s == '{') depth++;
                else if (*s == '}') depth--;
                else if (*s == '"' || *s == '\'' || *s == '`') { s = quoted(s, *s == '`'); if (!s) return NULL; }
            }
            if (depth) return NULL;
            s--;
        }
    }
    return *s ? s : NULL;
}

/* In what is typed a tab goes to the next of every four. */
static int column(const char *line, const char *to)
{
    int c = 0;
    for (; line < to; line++) if (*line == '\t') c += 4 - c % 4; else if (((u8)*line & 0xC0) != 0x80) c++;
    return c;
}

static void words(Parser *p, const char *text, int line, int col, bool one)
{
    VEC(int) in = { 0 };
    const char *s = text, *start = text;
    int open = 0;
    bool fresh = !one;
    vec_push(&in, 0);
    while (!p->failed) {
        if (fresh && !open) {               /* how far in is this line, if it has something */
            const char *q = s;
            while (*q == ' ' || *q == '\t') q++;
            if (*q && *q != '\n' && *q != '\r' && !(*q == '/' && q[1] == '/')) {
                int w = column(s, q);
                Token t = { .line = line, .col = w + 1, .s = q };
                if (w > in.v[in.n - 1]) { vec_push(&in, w); t.kind = T_IN; vec_push(&p->t, t); }
                while (w < in.v[in.n - 1]) { in.n--; t.kind = T_OUT; vec_push(&p->t, t); }
                if (w != in.v[in.n - 1]) fail_at(p, line, w + 1, "script.indent", "", 0);
            }
            fresh = false;
        }
        while (*s == ' ' || *s == '\t' || *s == '\r') s++;
        Token t = { .kind = T_SIGN, .line = line, .col = column(start, s) + col, .s = s, .n = 1 };
        if (*s == '/' && s[1] == '/') { while (*s && *s != '\n') s++; continue; }
        if (!*s) break;
        if (*s == '\n') {
            s++;
            line++;
            start = s;
            col = 1;
            fresh = true;
            if (!open && p->t.n && p->t.v[p->t.n - 1].kind != T_LINE && p->t.v[p->t.n - 1].kind != T_OUT) { t.kind = T_LINE; vec_push(&p->t, t); }
            continue;
        }
        if (digit(*s) || (*s == '.' && digit(s[1]))) {
            t.kind = T_NUMBER;
            if (!number(&s, &t.num)) fail_at(p, t.line, t.col, "script.number", t.s, (int)(s - t.s));
            if (*s == '%' && !operand(s + 1)) { t.kind = T_PERCENT; t.num /= 100; s++; }
            else if (letter(*s)) fail_at(p, t.line, t.col, "script.number", t.s, (int)(s + 1 - t.s));
        } else if (letter(*s)) {
            t.kind = T_NAME;
            while (letter(*s) || digit(*s)) s++;
        } else if (*s == '"' || *s == '\'' || *s == '`') {
            const char *end = quoted(s, *s == '`');
            if (!end) { fail_at(p, t.line, t.col, "script.quote", s, 1); break; }
            t.kind = *s == '`' ? T_TEMPLATE : T_TEXT;
            for (; s < end; s++) if (*s == '\n') { line++; start = s + 1; col = 1; }
            s = end + 1;
        } else if (*s == '@' && digit(s[1])) {
            t.kind = T_REF;
            for (s++; digit(*s); s++) t.color = t.color * 10 + (u32)(*s - '0');
        } else if (*s == '#') {
            char hex[8] = "#";
            int n = 0;
            for (s++; letter(*s) || digit(*s); s++) if (n < 7) hex[++n] = *s;
            if (n == 3) { hex[6] = hex[5] = hex[3]; hex[4] = hex[3] = hex[2]; hex[2] = hex[1]; }
            hex[7] = 0;
            t.kind = T_COLOR;
            if ((n != 3 && n != 6) || !parse_hex_color(hex, &t.color)) fail_at(p, t.line, t.col, "script.color", t.s, (int)(s - t.s));
        } else {
            static const struct { const char *s; int sign; } two[] = { { "...", SIGN_RANGE }, { "\xE2\x80\xA6", SIGN_RANGE }, { "==", OP_EQUAL }, { "!=", OP_OTHER }, { ">=", OP_LEAST }, { "<=", OP_MOST } };
            t.sign = 0;
            for (int i = 0; i < COUNT(two) && !t.sign; i++) if (str_starts(s, two[i].s)) { t.sign = two[i].sign; s += strlen(two[i].s); }
            if (!t.sign) {
                if (!strchr("+-*/%^()[],.=<>!", *s)) { fail_at(p, t.line, t.col, "script.sign", s, 1); break; }
                t.sign = (u8)*s++;
            }
            if (t.sign == '(' || t.sign == '[') open++;
            if ((t.sign == ')' || t.sign == ']') && open) open--;
        }
        t.n = (int)(s - t.s);
        vec_push(&p->t, t);
    }
    Token end = { .line = line, .col = column(start, s) + col, .s = s };
    if (!one && p->t.n && p->t.v[p->t.n - 1].kind != T_LINE) { end.kind = T_LINE; vec_push(&p->t, end); }
    for (; in.n > 1; in.n--) { end.kind = T_OUT; vec_push(&p->t, end); }
    end.kind = T_END;
    vec_push(&p->t, end);
    vec_free(&in);
}

/* ---- the tree ---- */

static Token *now(Parser *p) { return &p->t.v[p->at]; }
static bool is(Parser *p, int sign) { return now(p)->kind == T_SIGN && now(p)->sign == sign; }
static bool says(const Token *t, const char *w) { return t->kind == T_NAME && t->n == (int)strlen(w) && !memcmp(t->s, w, (size_t)t->n); }
static bool take(Parser *p, int sign) { if (!is(p, sign)) return false; p->at++; return true; }
static bool word(Parser *p, const char *w) { if (!says(now(p), w)) return false; p->at++; return true; }

static bool reserved(const Token *t)
{
    static const char *const all[] = { "each", "in", "if", "else", "and", "or", "not", "true", "false", "none" };
    for (int i = 0; i < COUNT(all); i++) if (says(t, all[i])) return true;
    return false;
}

static void *unexpected(Parser *p)
{
    const Token *t = now(p);
    if (t->kind == T_IN) return fail_at(p, t->line, t->col, "script.indent", "", 0);
    if (t->kind == T_END || t->kind == T_LINE || t->kind == T_OUT) return fail_at(p, t->line, t->col, "script.more", "", 0);
    /* a += 1 would be a = a + 1, that can never be */
    if (t->kind == T_SIGN && t->sign == '=' && p->at && t[-1].kind == T_SIGN && t[-1].sign > 0 && t[-1].sign < 256 && strchr("+-*/%^", t[-1].sign)) return fail_at(p, t->line, t->col, "script.compound", t[-1].s, 1);
    return fail_at(p, t->line, t->col, "script.unexpected", t->s, t->n);
}

static Expr *node(Parser *p, NodeKind kind, const Token *t)
{
    Expr *n = arena_alloc(p->arena, sizeof *n);
    memset(n, 0, sizeof *n);
    n->kind = kind;
    n->line = t->line;
    n->col = t->col;
    return n;
}

static const char *kept(Parser *p, const char *s, int n)
{
    char *t = arena_alloc(p->arena, (size_t)n + 1);
    memcpy(t, s, (size_t)n);
    t[n] = 0;
    return t;
}

typedef VEC(Expr *) Nodes;
static void put_kids(Parser *p, Expr *n, Nodes *k)
{
    n->kids = k->n;
    n->kid = arena_alloc(p->arena, (size_t)(k->n + 1) * sizeof *n->kid);
    if (k->n) memcpy(n->kid, k->v, (size_t)k->n * sizeof *n->kid);
    vec_free(k);
}

/* What a quoted text says. */
static Expr *literal(Parser *p, const Token *t, const char *s, int n)
{
    Expr *v = node(p, N_VALUE, t);
    char *o = arena_alloc(p->arena, (size_t)n + 1);
    int k = 0;
    for (int i = 0; i < n; i++) {
        char c = s[i];
        if (c == '\\' && i + 1 < n) { c = s[++i]; c = c == 'n' ? '\n' : c == 't' ? '\t' : c; }
        if (c != '\r') o[k++] = c;
    }
    o[k] = 0;
    v->v = (Value){ .kind = V_TEXT, .as.s = o };
    return v;
}

static Expr *value(Parser *p);

static Expr *template(Parser *p, const Token *t)
{
    Expr *n = node(p, N_TEMPLATE, t);
    Nodes kid = { 0 };
    const char *s = t->s + 1, *end = t->s + t->n - 1, *from = s;
    int line = t->line;
    while (s < end && !p->failed) {
        if (*s == '\n') line++;
        if (*s == '\\' && s + 1 < end) { s += 2; continue; }
        if (*s != '$' || s[1] != '{') { s++; continue; }
        if (s > from) vec_push(&kid, literal(p, t, from, (int)(s - from)));
        const char *a = s += 2;
        for (int depth = 1; depth; s++) {
            if (*s == '{') depth++;
            else if (*s == '}') depth--;
            else if (*s == '"' || *s == '\'' || *s == '`') s = quoted(s, true);
        }
        Parser in = { .arena = p->arena, .e = p->e, .deep = p->deep + 1 };
        if (in.deep > DEEPEST) { fail_at(p, t->line, t->col, "script.deep", "", 0); break; }
        const char *inside = kept(p, a, (int)(s - 1 - a));
        words(&in, inside, line, line == t->line ? t->col + (int)(a - t->s) : 1, true);
        Expr *v = in.failed ? NULL : value(&in);
        if (!in.failed && now(&in)->kind != T_END) unexpected(&in);
        p->failed |= in.failed;
        vec_free(&in.t);
        if (v) vec_push(&kid, v);
        for (const char *q = a; q < s; q++) line += *q == '\n';
        from = s;
    }
    if (from < end && !p->failed) vec_push(&kid, literal(p, t, from, (int)(end - from)));
    put_kids(p, n, &kid);
    return n;
}

static Nodes several(Parser *p, int close)
{
    Nodes k = { 0 };
    while (!p->failed && !take(p, close)) {
        const Token t = *now(p);
        bool label = close == ')' && t.kind == T_NAME && now(p)[1].kind == T_SIGN && now(p)[1].sign == '=';
        if (label) p->at += 2;
        Expr *v = value(p);
        if (!v) break;
        if (label) { Expr *l = node(p, N_LABEL, &t); l->s = kept(p, t.s, t.n); l->a = v; v = l; }
        vec_push(&k, v);
        if (!take(p, ',') && !is(p, close)) { unexpected(p); break; }
    }
    return k;
}

static Expr *first(Parser *p)
{
    const Token t = *now(p);
    Expr *n;
    switch (t.kind) {
    case T_NUMBER: case T_PERCENT: p->at++; n = node(p, N_VALUE, &t); n->v = v_number(t.num); return n;
    case T_COLOR: p->at++; n = node(p, N_VALUE, &t); n->v = v_color(t.color); return n;
    case T_REF: p->at++; n = node(p, N_REF, &t); n->v = v_number(t.color); return n;
    case T_TEXT: p->at++; return literal(p, &t, t.s + 1, t.n - 2);
    case T_TEMPLATE: p->at++; return template(p, &t);
    case T_NAME:
        if (says(&t, "true") || says(&t, "false") || says(&t, "none")) {
            p->at++;
            n = node(p, N_VALUE, &t);
            n->v = says(&t, "none") ? v_none() : v_bool(says(&t, "true"));
            return n;
        }
        if (reserved(&t)) return unexpected(p);
        p->at++;
        n = node(p, N_NAME, &t);
        n->s = kept(p, t.s, t.n);
        return n;
    case T_SIGN:
        if (take(p, '(')) {
            n = value(p);
            if (n && !take(p, ')')) return unexpected(p);
            return n;
        }
        if (take(p, '[')) {
            n = node(p, N_LIST, &t);
            Nodes k = several(p, ']');
            put_kids(p, n, &k);
            return p->failed ? NULL : n;
        }
        return unexpected(p);
    default: return unexpected(p);
    }
}

static Expr *after(Parser *p)
{
    Expr *n = first(p);
    while (n && !p->failed) {
        const Token t = *now(p);
        Expr *o;
        if (take(p, '.')) {
            const Token name = *now(p);
            if (name.kind != T_NAME) return unexpected(p);
            p->at++;
            o = node(p, N_MEMBER, &name);
            o->s = kept(p, name.s, name.n);
        } else if (take(p, '[')) {
            o = node(p, N_INDEX, &t);
            o->b = value(p);
            if (!o->b) return NULL;
            if (!take(p, ']')) return unexpected(p);
        } else if (take(p, '(')) {
            o = node(p, N_CALL, &t);
            Nodes k = several(p, ')');
            put_kids(p, o, &k);
            if (p->failed) return NULL;
        } else if (take(p, '!')) o = node(p, N_NOW, &t);
        else return n;
        o->a = n;
        n = o;
    }
    return n;
}

static Expr *two(Parser *p, NodeKind kind, const Token *t, int op, Expr *a, Expr *b)
{
    if (!a || !b) return NULL;
    Expr *n = node(p, kind, t);
    n->op = op;
    n->a = a;
    n->b = b;
    return n;
}

static Expr *sign(Parser *p)
{
    const Token t = *now(p);
    if (++p->deep > DEEPEST) return fail_at(p, t.line, t.col, "script.deep", "", 0);
    Expr *n;
    if (take(p, '-')) {
        Expr *a = sign(p);
        n = a ? node(p, N_MINUS, &t) : NULL;
        if (n) n->a = a;
    } else if (take(p, '+')) n = sign(p);
    else {
        n = after(p);
        const Token o = *now(p);
        if (n && take(p, '^')) n = two(p, N_BINARY, &o, '^', n, sign(p));       /* -2^2 is -4, and 2^3^2 is 2^9 */
    }
    p->deep--;
    return n;
}

static Expr *times(Parser *p)
{
    Expr *n = sign(p);
    while (n && (is(p, '*') || is(p, '/') || is(p, '%'))) { const Token t = *now(p); p->at++; n = two(p, N_BINARY, &t, t.sign, n, sign(p)); }
    return n;
}

static Expr *plus(Parser *p)
{
    Expr *n = times(p);
    while (n && (is(p, '+') || is(p, '-'))) { const Token t = *now(p); p->at++; n = two(p, N_BINARY, &t, t.sign, n, times(p)); }
    return n;
}

static Expr *range(Parser *p)
{
    Expr *n = plus(p);
    const Token t = *now(p);
    if (!n || !take(p, SIGN_RANGE)) return n;
    n = two(p, N_RANGE, &t, 0, n, plus(p));
    if (n && word(p, "by") && !(n->c = plus(p))) return NULL;
    return n;
}

static Expr *compared(Parser *p)
{
    Expr *n = range(p);
    while (n && (is(p, '<') || is(p, '>') || is(p, OP_EQUAL) || is(p, OP_OTHER) || is(p, OP_LEAST) || is(p, OP_MOST))) { const Token t = *now(p); p->at++; n = two(p, N_BINARY, &t, t.sign, n, range(p)); }
    return n;
}

static Expr *negated(Parser *p)
{
    const Token t = *now(p);
    int k = 0;
    while (word(p, "not")) k++;
    Expr *n = compared(p);
    for (; n && k; k--) { Expr *o = node(p, N_NOT, &t); o->a = n; n = o; }
    return n;
}

static Expr *both(Parser *p)
{
    Expr *n = negated(p);
    while (n && says(now(p), "and")) { const Token t = *now(p); p->at++; n = two(p, N_AND, &t, 0, n, negated(p)); }
    return n;
}

static Expr *value(Parser *p)
{
    const Token s = *now(p);
    if (++p->deep > DEEPEST) return fail_at(p, s.line, s.col, "script.deep", "", 0);
    Expr *n = both(p);
    while (n && says(now(p), "or")) { const Token t = *now(p); p->at++; n = two(p, N_OR, &t, 0, n, both(p)); }
    p->deep--;
    return n;
}

static Expr *block(Parser *p);

static Expr *inside(Parser *p)
{
    const Token t = *now(p);
    if (t.kind != T_LINE) return unexpected(p);
    p->at++;
    if (now(p)->kind != T_IN) return fail_at(p, now(p)->line, now(p)->col, "script.empty", "", 0);
    p->at++;
    if (++p->deep > DEEPEST) return fail_at(p, t.line, t.col, "script.deep", "", 0);
    Expr *n = block(p);
    p->deep--;
    if (n && now(p)->kind == T_OUT) p->at++;
    return n;
}

static Expr *condition(Parser *p, const Token *t)
{
    Expr *n = node(p, N_IF, t);
    if (!(n->a = value(p)) || !(n->b = inside(p))) return NULL;
    const Token e = *now(p);
    if (word(p, "else")) {
        n->c = word(p, "if") ? condition(p, &e) : inside(p);
        if (!n->c) return NULL;
    }
    return n;
}

static Expr *assignment(Parser *p)
{
    Expr *n = value(p);
    if (!n) return NULL;
    const Token t = *now(p);
    if (!take(p, '=')) return n;
    if (n->kind != N_NAME && n->kind != N_MEMBER && n->kind != N_INDEX) return fail_at(p, n->line, n->col, "script.target", "", 0);
    return two(p, N_ASSIGN, &t, 0, n, assignment(p));
}

static Expr *statement(Parser *p)
{
    const Token t = *now(p);
    if (word(p, "if")) return condition(p, &t);
    if (word(p, "each")) {
        Expr *n = node(p, N_EACH, &t);
        const Token name = *now(p);
        if (name.kind != T_NAME || reserved(&name)) return unexpected(p);
        p->at++;
        n->s = kept(p, name.s, name.n);
        if (word(p, "in") && !(n->a = value(p))) return NULL;
        return (n->b = inside(p)) ? n : NULL;
    }
    Expr *n = assignment(p);
    if (!n) return NULL;
    if (now(p)->kind != T_LINE) return unexpected(p);
    p->at++;
    return n;
}

static Expr *block(Parser *p)
{
    Expr *n = node(p, N_BLOCK, now(p));
    Nodes k = { 0 };
    while (!p->failed && now(p)->kind != T_END && now(p)->kind != T_OUT) {
        Expr *s = statement(p);
        if (s) vec_push(&k, s);
    }
    put_kids(p, n, &k);
    return p->failed ? NULL : n;
}

static Expr *parse(Arena *a, const char *text, ScriptError *e, bool one)
{
    Parser p = { .arena = a, .e = e };
    memset(e, 0, sizeof *e);
    words(&p, text, 1, 1, one);
    Expr *n = p.failed ? NULL : one ? value(&p) : block(&p);
    if (!p.failed && now(&p)->kind != T_END) unexpected(&p);
    vec_free(&p.t);
    return p.failed ? NULL : n;
}

Expr *script_parse(Arena *a, const char *text, ScriptError *e) { return parse(a, text, e, false); }
Expr *script_parse_value(Arena *a, const char *text, ScriptError *e) { return parse(a, text, e, true); }

bool script_opens(const char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    static const char *const all[] = { "each", "if", "else" };
    for (int i = 0; i < COUNT(all); i++) {
        size_t n = strlen(all[i]);
        if (!strncmp(s, all[i], n) && !letter(s[n]) && !digit(s[n])) return true;
    }
    return false;
}
