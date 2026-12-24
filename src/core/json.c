#include "core/json.h"

#define MAX_DEPTH 64

typedef struct { const char *p, *end; Arena *arena; int depth; } Parser;

static void skip(Parser *s)
{
    while (s->p < s->end && (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r')) s->p++;
}

static int hex4(Parser *s)
{
    if (s->end - s->p < 4) return -1;
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = *s->p++;
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
              : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        v = v << 4 | d;
    }
    return v;
}

static const char *string(Parser *s)
{
    if (s->p >= s->end || *s->p != '"') return NULL;
    const char *q = ++s->p;
    while (q < s->end && *q != '"') q += *q == '\\' ? 2 : 1;
    if (q >= s->end) return NULL;
    char *out = arena_alloc(s->arena, (size_t)(q - s->p) + 1), *o = out;    /* escapes only shrink */
    while (*s->p != '"') {
        if ((u8)*s->p < 0x20) return NULL;
        if (*s->p != '\\') { *o++ = *s->p++; continue; }
        s->p++;
        char c = *s->p++;
        switch (c) {
        case 'n': *o++ = '\n'; break;
        case 't': *o++ = '\t'; break;
        case 'r': *o++ = '\r'; break;
        case 'b': *o++ = '\b'; break;
        case 'f': *o++ = '\f'; break;
        case '"': case '\\': case '/': *o++ = c; break;
        case 'u': {
            int a = hex4(s);
            if (a < 0) return NULL;
            u32 cp = (u32)a;
            if (cp >= 0xD800 && cp < 0xDC00 && s->end - s->p >= 6 && s->p[0] == '\\' && s->p[1] == 'u') {
                s->p += 2;
                int b = hex4(s);
                if (b < 0xDC00 || b > 0xDFFF) return NULL;
                cp = 0x10000 + ((cp - 0xD800) << 10) + ((u32)b - 0xDC00);
            }
            if (!cp || (cp >= 0xD800 && cp < 0xE000)) cp = 0xFFFD;
            o += utf8_put(o, cp);
            break;
        }
        default: return NULL;
        }
    }
    s->p++;
    *o = 0;
    return out;
}

static Json *value(Parser *s);

static bool members(Parser *s, Json *j, char close)
{
    Json **tail = &j->child;
    s->p++;
    skip(s);
    if (s->p < s->end && *s->p == close) { s->p++; return true; }
    for (;;) {
        const char *key = NULL;
        skip(s);
        if (close == '}') {
            if (!(key = string(s))) return false;
            skip(s);
            if (s->p >= s->end || *s->p++ != ':') return false;
        }
        Json *c = value(s);
        if (!c) return false;
        c->key = key;
        *tail = c;
        tail = &c->next;
        j->count++;
        skip(s);
        if (s->p >= s->end) return false;
        char ch = *s->p++;
        if (ch == close) return true;
        if (ch != ',') return false;
    }
}

static bool word(Parser *s, const char *w)
{
    size_t n = strlen(w);
    if ((size_t)(s->end - s->p) < n || memcmp(s->p, w, n)) return false;
    s->p += n;
    return true;
}

static Json *value(Parser *s)
{
    skip(s);
    if (s->p >= s->end || s->depth >= MAX_DEPTH) return NULL;
    Json *j = arena_alloc(s->arena, sizeof *j);
    char c = *s->p;
    if (c == '{' || c == '[') {
        j->type = c == '{' ? JSON_OBJ : JSON_ARR;
        s->depth++;
        bool ok = members(s, j, c == '{' ? '}' : ']');
        s->depth--;
        return ok ? j : NULL;
    }
    if (c == '"') {
        j->type = JSON_STR;
        return (j->str = string(s)) ? j : NULL;
    }
    if (c == 't' && word(s, "true")) { j->type = JSON_BOOL; j->num = 1; return j; }
    if (c == 'f' && word(s, "false")) { j->type = JSON_BOOL; return j; }
    if (c == 'n' && word(s, "null")) return j;
    char num[64];
    int n = 0;
    while (s->p < s->end && n < 63 && *s->p && strchr("+-0123456789.eE", *s->p)) num[n++] = *s->p++;
    num[n] = 0;
    char *stop;
    j->type = JSON_NUM;
    j->num = strtod(num, &stop);
    return n && !*stop && isfinite(j->num) ? j : NULL;
}

bool json_parse(JsonDoc *d, const char *text, size_t n)
{
    memset(d, 0, sizeof *d);
    if (n >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) { text += 3; n -= 3; }
    Parser s = { text, text + n, &d->arena, 0 };
    d->root = value(&s);
    skip(&s);
    if (!d->root || s.p != s.end) { json_free(d); return false; }
    return true;
}

void json_free(JsonDoc *d) { arena_free(&d->arena); d->root = NULL; }

const Json *json_get(const Json *o, const char *key)
{
    if (o && o->type == JSON_OBJ) json_each(c, o) if (!strcmp(c->key, key)) return c;
    return NULL;
}

const char *json_str(const Json *o, const char *key, const char *def)
{
    const Json *j = json_get(o, key);
    return j && j->type == JSON_STR ? j->str : def;
}

double json_num(const Json *o, const char *key, double def)
{
    const Json *j = json_get(o, key);
    return j && j->type == JSON_NUM ? j->num : def;
}

bool json_bool(const Json *o, const char *key, bool def)
{
    const Json *j = json_get(o, key);
    return j && j->type == JSON_BOOL ? j->num != 0 : def;
}

static void quoted(StrBuf *b, const char *s)
{
    sb_puts(b, "\"");
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') { char e[2] = { '\\', *s }; sb_add(b, e, 2); }
        else if (*s == '\n') sb_puts(b, "\\n");
        else if ((u8)*s < 0x20) sb_printf(b, "\\u%04x", *s);
        else sb_add(b, s, 1);
    }
    sb_puts(b, "\"");
}

static void lead(JsonOut *w, const char *key)
{
    if (w->comma) sb_puts(&w->sb, ",");
    if (w->depth) {
        sb_puts(&w->sb, "\n");
        for (int i = 0; i < w->depth; i++) sb_puts(&w->sb, "  ");
    }
    if (key) { quoted(&w->sb, key); sb_puts(&w->sb, ": "); }
    w->comma = true;
}

void jw_begin(JsonOut *w, const char *key, char bracket)
{
    lead(w, key);
    sb_add(&w->sb, &bracket, 1);
    w->depth++;
    w->comma = false;
}

void jw_end(JsonOut *w, char bracket)
{
    w->depth--;
    if (w->comma) {
        sb_puts(&w->sb, "\n");
        for (int i = 0; i < w->depth; i++) sb_puts(&w->sb, "  ");
    }
    sb_add(&w->sb, &bracket, 1);
    w->comma = true;
    if (!w->depth) sb_puts(&w->sb, "\n");
}

void jw_str(JsonOut *w, const char *key, const char *v) { lead(w, key); quoted(&w->sb, v ? v : ""); }
void jw_bool(JsonOut *w, const char *key, bool v) { lead(w, key); sb_puts(&w->sb, v ? "true" : "false"); }
void jw_num(JsonOut *w, const char *key, double v) { lead(w, key); sb_printf(&w->sb, "%.10g", isfinite(v) ? v : 0.0); }
