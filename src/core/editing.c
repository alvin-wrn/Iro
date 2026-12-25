#include "core/editing.h"

#define MOST_STEPS 300

static void forget(Editing *e, int from)
{
    while (e->steps.n > from) mem_free(e->steps.v[--e->steps.n].s);
}

static void put(Editing *e, const char *s)
{
    char *t = mem_strdup(s);
    mem_free(e->s);
    e->s = t;
    e->n = (int)strlen(t);
}

void editing_begin(Editing *e, const char *s)
{
    editing_end(e);
    put(e, s);
    e->at = e->mark = e->n;
}

void editing_end(Editing *e)
{
    forget(e, 0);
    vec_free(&e->steps);
    mem_free(e->s);
    memset(e, 0, sizeof *e);
}

void editing_insert(Editing *e, const char *s)
{
    int a = editing_from(e), b = editing_to(e), n = 0;
    char *in = mem_alloc(strlen(s) + 1);
    for (; *s; s++) {
        if (*s == '\r') { if (s[1] != '\n') in[n++] = '\n'; }
        else if ((u8)*s >= 0x20 || *s == '\n' || *s == '\t') in[n++] = *s;
    }
    if (a != b || n) {
        forget(e, e->step);
        if (e->step == MOST_STEPS) { mem_free(e->steps.v[0].s); vec_remove(&e->steps, 0); e->step--; }
        vec_push(&e->steps, ((EditingStep){ mem_strdup(e->s), e->at }));
        e->step++;
        char *t = mem_alloc((size_t)(e->n - (b - a) + n) + 1);
        memcpy(t, e->s, (size_t)a);
        memcpy(t + a, in, (size_t)n);
        memcpy(t + a + n, e->s + b, (size_t)(e->n - b));
        mem_free(e->s);
        e->s = t;
        e->n += n - (b - a);
        e->at = e->mark = a + n;
    }
    mem_free(in);
}

static int one(const Editing *e, int i, int way)
{
    do i += way; while (i > 0 && i < e->n && ((u8)e->s[i] & 0xC0) == 0x80);
    return iclamp(i, 0, e->n);
}

static bool blank(char c) { return c == ' ' || c == '\n' || c == '\t'; }

int editing_back(const Editing *e, int i, bool word)
{
    if (!word) return one(e, i, -1);
    while (i > 0 && blank(e->s[i - 1])) i--;
    while (i > 0 && !blank(e->s[i - 1])) i--;
    return i;
}

int editing_ahead(const Editing *e, int i, bool word)
{
    if (!word) return one(e, i, 1);
    while (i < e->n && !blank(e->s[i])) i++;
    while (i < e->n && blank(e->s[i])) i++;
    return i;
}

void editing_word(Editing *e, int i)
{
    int a = i, b = i;
    while (a > 0 && !blank(e->s[a - 1])) a--;
    while (b < e->n && !blank(e->s[b])) b++;
    e->mark = a;
    e->at = b;
}

/* The step keeps what is left behind, so that it can be gone back to. */
static void swap(Editing *e, EditingStep *p)
{
    EditingStep now = { mem_strdup(e->s), e->at };
    put(e, p->s);
    e->at = e->mark = imin(p->at, e->n);
    mem_free(p->s);
    *p = now;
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
