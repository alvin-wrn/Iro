#include "core/editing.h"
#include "core/str.h"

#define MOST_STEPS 300

static void step_free(EditingStep *p) { mem_free(p->s); mem_free(p->who); vec_free(&p->c); }
static void forget(Editing *e, int from) { while (e->steps.n > from) step_free(&e->steps.v[--e->steps.n]); }

static EditingStep now(const Editing *e)
{
    EditingStep p = { .s = mem_strdup(e->s), .main = e->main };
    p.who = mem_alloc((size_t)(e->n + 1) * sizeof *p.who);
    memcpy(p.who, e->who, (size_t)e->n * sizeof *p.who);
    for (int i = 0; i < e->c.n; i++) vec_push(&p.c, e->c.v[i]);
    return p;
}

void editing_put(Editing *e, int at, int mark)
{
    e->c.n = 0;
    vec_push(&e->c, ((Caret){ at, mark, -1 }));
    e->main = 0;
    e->whole = false;
}

void editing_begin(Editing *e, const char *s)
{
    editing_end(e);
    e->s = mem_strdup(s);
    e->n = (int)strlen(s);
    e->who = mem_alloc((size_t)(e->n + 1) * sizeof *e->who);
    for (int i = 0; i < e->n; i++) e->who[i] = i;
    editing_put(e, e->n, e->n);
}

void editing_end(Editing *e)
{
    forget(e, 0);
    vec_free(&e->steps);
    vec_free(&e->c);
    mem_free(e->s);
    mem_free(e->who);
    memset(e, 0, sizeof *e);
}

bool editing_some(const Editing *e)
{
    for (int i = 0; i < e->c.n; i++) if (e->c.v[i].at != e->c.v[i].mark) return true;
    return false;
}

/* ---- several at once ---- */

void editing_tidy(Editing *e)
{
    Caret main = *editing_main(e);
    for (int i = 1; i < e->c.n; i++)
        for (int k = i; k > 0 && caret_from(e->c.v[k]) < caret_from(e->c.v[k - 1]); k--) { Caret t = e->c.v[k]; e->c.v[k] = e->c.v[k - 1]; e->c.v[k - 1] = t; }
    int n = 0;
    for (int i = 0; i < e->c.n; i++) {
        Caret c = e->c.v[i], *p = n ? &e->c.v[n - 1] : NULL;
        bool points = p && (c.at == c.mark || p->at == p->mark);
        if (!p || caret_from(c) > caret_to(*p) || (caret_from(c) == caret_to(*p) && !points)) { e->c.v[n++] = c; continue; }
        int a = caret_from(*p), b = imax(caret_to(*p), caret_to(c));
        bool forward = p->at != p->mark ? p->at > p->mark : c.at >= c.mark;
        *p = (Caret){ forward ? b : a, forward ? a : b, -1 };
    }
    e->c.n = n;
    e->main = n - 1;
    for (int i = 0; i < n; i++) if (caret_from(main) >= caret_from(e->c.v[i]) && caret_to(main) <= caret_to(e->c.v[i])) { e->main = i; break; }
}

void editing_alone(Editing *e)
{
    Caret c = *editing_main(e);
    editing_put(e, c.at, c.mark);
}

static void add(Editing *e, int at, int mark)
{
    vec_push(&e->c, ((Caret){ at, mark, -1 }));
    e->main = e->c.n - 1;
    editing_tidy(e);
}

void editing_also(Editing *e, int at)
{
    for (int i = 0; i < e->c.n; i++) {
        Caret c = e->c.v[i];
        if (c.at == c.mark ? c.at != at : at <= caret_from(c) || at >= caret_to(c)) continue;
        if (e->c.n == 1) return;
        vec_remove(&e->c, i);
        if (e->main >= i) e->main = imax(0, e->main - 1);
        return;
    }
    add(e, at, at);
}

/* ---- words ---- */

static int one(const Editing *e, int i, int way)
{
    do i += way; while (i > 0 && i < e->n && ((u8)e->s[i] & 0xC0) == 0x80);
    return iclamp(i, 0, e->n);
}

/* 0: blank, 1: signs, 2: letters and figures. Of the letter that begins there. */
static int kind(const Editing *e, int i)
{
    const char *s = e->s + i;
    if (*s == ' ' || *s == '\n' || *s == '\t') return 0;
    const char *p = s;
    u32 c = utf8_next(&p);
    if (c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x3000) return 0;
    if (c == '_' || (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z')) return 2;
    u8 was = i ? (u8)s[-1] : 0, next = (u8)*p;
    bool digits = was >= '0' && was <= '9' && next >= '0' && next <= '9';
    if (c == '.' || c == ',') return digits ? 2 : 1;                /* 12.5 is one thing */
    if (c == '\'' || c == 0x2019) return ((was | 32) >= 'a' && (was | 32) <= 'z' && ((next | 32) >= 'a' && (next | 32) <= 'z')) || (was >= 0x80 && next >= 0x80) ? 2 : 1;
    if (c < 0x80 || c == 0xA1 || c == 0xA7 || c == 0xAB || c == 0xB0 || c == 0xB1 || c == 0xB7 || c == 0xBB || c == 0xBF || c == 0xD7 || c == 0xF7) return 1;
    return (c >= 0x2010 && c <= 0x2BFF) || (c >= 0x3001 && c <= 0x3003) || (c >= 0x3008 && c <= 0x3011) ? 1 : 2;
}

/* The blanks and what is before them, all of one kind; the end of a line stops it. */
int editing_back(const Editing *e, int i, bool word)
{
    int was = i;
    if (!word || !i || e->s[i - 1] == '\n') return one(e, i, -1);
    while (i > 0 && e->s[i - 1] != '\n' && !kind(e, one(e, i, -1))) i = one(e, i, -1);
    if (!i || e->s[i - 1] == '\n') return i < was ? i : one(e, i, -1);
    for (int k = kind(e, one(e, i, -1)); i > 0 && kind(e, one(e, i, -1)) == k;) i = one(e, i, -1);
    return i;
}

int editing_ahead(const Editing *e, int i, bool word)
{
    if (!word || i >= e->n) return one(e, i, 1);
    if (e->s[i] == '\n') i++;
    else for (int k = kind(e, i); k && i < e->n && kind(e, i) == k;) i = one(e, i, 1);
    while (i < e->n && e->s[i] != '\n' && !kind(e, i)) i = one(e, i, 1);
    return i;
}

void editing_span(const Editing *e, int at, Span by, int *from, int *to)
{
    int a = at, b = at;
    if (by == SPAN_LINE) {
        while (a > 0 && e->s[a - 1] != '\n') a--;
        while (b < e->n && e->s[b] != '\n') b++;
    } else if (by == SPAN_WORD && e->n) {
        /* of two that touch there, the one with more to it */
        int k = b < e->n ? kind(e, b) : 0;
        if (a > 0) k = imax(k, kind(e, one(e, a, -1)));
        while (a > 0 && e->s[a - 1] != '\n' && kind(e, one(e, a, -1)) == k) a = one(e, a, -1);
        while (b < e->n && e->s[b] != '\n' && kind(e, b) == k) b = one(e, b, 1);
    }
    *from = a;
    *to = b;
}

static void word(const Editing *e, Caret *c)
{
    int a, b;
    editing_span(e, c->at, SPAN_WORD, &a, &b);
    *c = (Caret){ b, a, -1 };
}
void editing_word(Editing *e) { word(e, editing_main(e)); editing_tidy(e); }

bool editing_next(Editing *e)
{
    bool some = false;
    for (int i = 0; i < e->c.n; i++) if (e->c.v[i].at == e->c.v[i].mark) { word(e, &e->c.v[i]); some = true; }
    if (some) { e->whole = true; editing_tidy(e); return editing_some(e); }
    Caret m = *editing_main(e);
    int a = caret_from(m), n = caret_to(m) - a;
    for (int k = 1; k <= e->n; k++) {               /* from there on, and then from the beginning */
        int i = (a + k) % (e->n + 1);
        if (i + n > e->n || memcmp(e->s + i, e->s + a, (size_t)n)) continue;
        if (e->whole && ((i > 0 && kind(e, one(e, i, -1)) == 2 && kind(e, i) == 2) || (i + n < e->n && kind(e, i + n) == 2 && kind(e, one(e, i + n, -1)) == 2))) continue;
        bool taken = false;
        for (int j = 0; j < e->c.n; j++) taken |= i < caret_to(e->c.v[j]) && i + n > caret_from(e->c.v[j]);
        if (taken) continue;
        add(e, m.at > m.mark ? i + n : i, m.at > m.mark ? i : i + n);
        return true;
    }
    return false;
}

char *editing_chosen(const Editing *e)
{
    StrBuf s = { 0 };
    bool first = true;
    for (int i = 0; i < e->c.n; i++) {
        Caret c = e->c.v[i];
        if (c.at == c.mark) continue;
        if (!first) sb_add(&s, "\n", 1);
        first = false;
        sb_add(&s, e->s + caret_from(c), (size_t)(caret_to(c) - caret_from(c)));
    }
    char *t = mem_strdup(s.n ? s.s : "");
    sb_free(&s);
    return t;
}

/* ---- changes ---- */

void editing_insert(Editing *e, const char *s)
{
    int n = 0, lines = 1;
    char *in = mem_alloc(strlen(s) + 1);
    for (; *s; s++) {
        if (*s == '\r') { if (s[1] != '\n') in[n++] = '\n'; }
        else if ((u8)*s >= 0x20 || *s == '\n' || *s == '\t') in[n++] = *s;
    }
    if (editing_some(e) || n) {
        forget(e, e->step);
        if (e->step == MOST_STEPS) { step_free(&e->steps.v[0]); vec_remove(&e->steps, 0); e->step--; }
        EditingStep before = now(e);
        vec_push(&e->steps, before);
        e->step++;
        for (int i = 0; i < n; i++) lines += in[i] == '\n';
        bool each = e->c.n > 1 && lines == e->c.n;
        StrBuf t = { 0 };
        VEC(int) who = { 0 };
        const char *from = in;
        int last = 0;
        for (int i = 0; i < e->c.n; i++) {
            Caret *c = &e->c.v[i];
            const char *end = each && i + 1 < e->c.n ? strchr(from, '\n') : in + n;
            sb_add(&t, e->s + last, (size_t)(caret_from(*c) - last));
            sb_add(&t, from, (size_t)(end - from));
            while (last < caret_from(*c)) vec_push(&who, e->who[last++]);
            while (who.n < (int)t.n) vec_push(&who, -1);
            last = caret_to(*c);
            c->at = c->mark = (int)t.n;
            c->goal = -1;
            if (each) from = end + 1;
        }
        sb_add(&t, e->s + last, (size_t)(e->n - last));
        while (last < e->n) vec_push(&who, e->who[last++]);
        mem_free(e->who);
        e->who = mem_alloc((size_t)(who.n + 1) * sizeof *e->who);
        if (who.n) memcpy(e->who, who.v, (size_t)who.n * sizeof *e->who);
        vec_free(&who);
        mem_free(e->s);
        e->s = mem_strdup(t.n ? t.s : "");
        e->n = (int)t.n;
        sb_free(&t);
        editing_tidy(e);
    }
    mem_free(in);
}

/* The step keeps what is left behind, so that it can be gone back to. */
static void swap(Editing *e, EditingStep *p)
{
    EditingStep left = now(e);
    mem_free(e->s);
    mem_free(e->who);
    vec_free(&e->c);
    e->s = p->s;
    e->who = p->who;
    e->n = (int)strlen(p->s);
    memcpy(&e->c, &p->c, sizeof e->c);
    e->main = p->main;
    *p = left;
}

bool editing_undo(Editing *e)
{
    if (!e->step) return false;
    swap(e, &e->steps.v[--e->step]);
    return true;
}

bool editing_redo(Editing *e)
{
    if (e->step >= e->steps.n) return false;
    swap(e, &e->steps.v[e->step++]);
    return true;
}
