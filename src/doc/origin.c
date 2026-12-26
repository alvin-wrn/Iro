#include "doc/origin.h"
#include "core/str.h"
#include "platform/win.h"

Retouch *retouch_new(int w, int h)
{
    size_t n = (size_t)w * (size_t)h;
    Retouch *r = mem_alloc(sizeof *r);
    r->refs = 1;
    r->w = w;
    r->h = h;
    r->paint = calloc(n, 6);
    if (!r->paint) { mem_free(r); return NULL; }
    r->keep = (u8 *)(r->paint + n);
    r->mine = r->keep + n;
    memset(r->keep, 255, n);
    return r;
}

Retouch *retouch_ref(Retouch *r) { InterlockedIncrement(&r->refs); return r; }

void retouch_free(Retouch *r)
{
    if (!r || InterlockedDecrement(&r->refs)) return;
    free(r->paint);
    mem_free(r);
}

/* Where each byte of `a` is in `b`, or -1. What is alike at both ends is the same; in the
   middle, the most that can be kept in order. */
static void still(const char *a, const char *b, int *to)
{
    int n = (int)strlen(a), m = (int)strlen(b), head = 0, tail = 0;
    while (head < n && head < m && a[head] == b[head]) head++;
    while (tail < n - head && tail < m - head && a[n - 1 - tail] == b[m - 1 - tail]) tail++;
    for (int i = 0; i < n; i++) to[i] = i < head ? i : i >= n - tail ? i + m - n : -1;
    int w = n - head - tail, h = m - head - tail;
    if (!w || !h || (i64)w * h > 4000000) return;
    u16 *most = mem_alloc((size_t)(w + 1) * (size_t)(h + 1) * sizeof *most);
    #define MOST(i, j) most[(size_t)(i) * (size_t)(h + 1) + (size_t)(j)]
    for (int i = w - 1; i >= 0; i--) for (int j = h - 1; j >= 0; j--)
        MOST(i, j) = a[head + i] == b[head + j] ? (u16)(MOST(i + 1, j + 1) + 1) : MOST(i + 1, j) > MOST(i, j + 1) ? MOST(i + 1, j) : MOST(i, j + 1);
    for (int i = 0, j = 0; i < w && j < h;) {
        if (a[head + i] == b[head + j]) to[head + i++] = head + j++;
        else if (MOST(i + 1, j) >= MOST(i, j + 1)) i++;
        else j++;
    }
    #undef MOST
    mem_free(most);
}

/* Where the letter that began there begins now, or -1: all of its bytes have to be together. */
static int went(const char *was, int n, const int *to, int at)
{
    if (at < 0 || at >= n || to[at] < 0) return -1;
    for (int k = 1; at + k < n && ((u8)was[at + k] & 0xC0) == 0x80; k++) if (to[at + k] != to[at] + k) return -1;
    return to[at];
}

Origin *origin_saying(const Origin *o, const char *text)
{
    Origin like = *o;
    if (!o->touches && !o->picks) return origin_new(o, text);
    const char *was = o->text ? o->text : "";
    int n = (int)strlen(was), *to = mem_alloc((size_t)(n + 1) * sizeof *to);
    still(was, text, to);
    like.touch = mem_alloc((size_t)(o->touches + 1) * sizeof *like.touch);
    like.pick = mem_alloc((size_t)(o->picks + 1) * sizeof *like.pick);
    like.touches = like.picks = 0;
    for (int i = 0; i < o->touches; i++) { int at = went(was, n, to, o->touch[i].at); if (at >= 0) like.touch[like.touches++] = (Touch){ at, o->touch[i].r }; }
    for (int i = 0; i < o->picks; i++) { int at = went(was, n, to, o->pick[i].at); if (at >= 0) like.pick[like.picks++] = (Pick){ at, o->pick[i].form }; }
    Origin *made = origin_new(&like, text);
    mem_free(like.touch);
    mem_free(like.pick);
    mem_free(to);
    return made;
}

Origin *origin_new(const Origin *like, const char *text)
{
    Origin *o = mem_alloc(sizeof *o);
    *o = *like;
    o->refs = 1;
    if (!text) text = like->text;
    o->text = text ? mem_strdup(text) : NULL;
    o->touch = o->touches ? mem_alloc((size_t)o->touches * sizeof *o->touch) : NULL;
    for (int i = 0; i < o->touches; i++) o->touch[i] = (Touch){ like->touch[i].at, retouch_ref(like->touch[i].r) };
    o->form = o->forms ? mem_alloc((size_t)o->forms * sizeof *o->form) : NULL;
    for (int i = 0; i < o->forms; i++) o->form[i] = (Variant){ form_ref(like->form[i].f), like->form[i].all };
    o->spare = o->spares ? mem_alloc((size_t)o->spares * sizeof *o->spare) : NULL;
    if (o->spares) memcpy(o->spare, like->spare, (size_t)o->spares * sizeof *o->spare);
    o->rail = form_ref(like->rail);
    o->pick = o->picks ? mem_alloc((size_t)o->picks * sizeof *o->pick) : NULL;
    for (int i = 0; i < o->picks; i++) {        /* nearly always in order already */
        Pick p = like->pick[i];
        int k = i;
        for (; k && o->pick[k - 1].at > p.at; k--) o->pick[k] = o->pick[k - 1];
        o->pick[k] = p;
    }
    return o;
}

void origin_bare(Origin *o)
{
    o->text = NULL;
    o->touch = NULL;
    o->form = NULL;
    o->pick = NULL;
    o->touches = o->forms = o->picks = 0;
}

Origin *origin_ref(Origin *o) { if (o) InterlockedIncrement(&o->refs); return o; }

void origin_free(Origin *o)
{
    if (!o || InterlockedDecrement(&o->refs)) return;
    for (int i = 0; i < o->touches; i++) retouch_free(o->touch[i].r);
    for (int i = 0; i < o->forms; i++) form_free(o->form[i].f);
    form_free(o->rail);
    mem_free(o->spare);
    mem_free(o->form);
    mem_free(o->pick);
    mem_free(o->touch);
    mem_free(o->text);
    mem_free(o);
}

Origin *origin_railed(const Origin *o, TextPlace place, Form *rail)
{
    Origin like = *o;
    like.place = rail ? place : TEXT_FREE;
    like.rail = like.place ? rail : NULL;
    return origin_new(&like, NULL);
}

void origin_name(const Origin *o, char *out, size_t cap)
{
    if (o->kind == ORIGIN_IMAGE) {
        str_copy(out, cap, o->res);
        char *dot = strrchr(out, '.');
        if (dot && dot != out) *dot = 0;
        return;
    }
    if (o->kind == ORIGIN_SHAPE) { str_copy(out, cap, o->family); return; }
    const char *s = o->text ? o->text : "";
    while (*s == '\n' || *s == ' ') s++;
    char line[160];
    str_copy(line, sizeof line, s);
    line[strcspn(line, "\n")] = 0;
    str_copy(out, cap, line);
}

/* ---- letters drawn by hand ---- */

const Form *origin_variant(const Origin *o, u32 id)
{
    for (int i = 0; i < o->forms; i++) if (o->form[i].f->id == id) return o->form[i].f;
    return NULL;
}

u32 origin_usual(const Origin *o, u32 cp)
{
    for (int i = 0; i < o->forms; i++) if (o->form[i].all && o->form[i].f->cp == cp) return o->form[i].f->id;
    return 0;
}

static int pick_at(const Origin *o, int at)     /* the first one that is not before */
{
    int a = 0, b = o->picks;
    while (a < b) { int m = (a + b) / 2; if (o->pick[m].at < at) a = m + 1; else b = m; }
    return a;
}

const Form *origin_form(const Origin *o, int at, u32 cp)
{
    if (!o->forms) return NULL;
    int k = pick_at(o, at);
    if (k < o->picks && o->pick[k].at == at) {
        const Form *f = origin_variant(o, o->pick[k].form);
        if (!o->pick[k].form || (f && f->cp == cp)) return f;
    }
    u32 id = origin_usual(o, cp);
    return id ? origin_variant(o, id) : NULL;
}

static u32 letter_at(const Origin *o, int at)
{
    if (!o->text || at < 0 || at >= (int)strlen(o->text)) return 0;
    const char *s = o->text + at;
    return utf8_next(&s);
}

static void unpick(Origin *o, int k) { memmove(o->pick + k, o->pick + k + 1, (size_t)(--o->picks - k) * sizeof *o->pick); }

Origin *origin_with(const Origin *o, Form *f, bool all)
{
    Origin *n = origin_new(o, NULL);
    int at = 0;
    while (at < n->forms && n->form[at].f->id != f->id) at++;
    if (at == n->forms) {
        n->form = mem_realloc(n->form, (size_t)(n->forms + 1) * sizeof *n->form);
        n->form[n->forms++].f = NULL;
    }
    form_free(n->form[at].f);
    for (int i = 0; all && i < n->forms; i++) if (i != at && n->form[i].f->cp == f->cp) n->form[i].all = false;
    n->form[at] = (Variant){ form_ref(f), all };
    return n;
}

Origin *origin_renew(const Origin *o)
{
    Origin *n = origin_new(o, NULL);
    for (int i = 0; i < n->forms; i++) {
        Form *f = form_new(n->form[i].f);
        form_renew(f);
        for (int k = 0; k < n->picks; k++) if (n->pick[k].form == n->form[i].f->id) n->pick[k].form = f->id;
        form_free(n->form[i].f);
        n->form[i].f = f;
    }
    if (n->rail) {
        Form *f = form_new(n->rail);
        form_renew(f);
        form_free(n->rail);
        n->rail = f;
    }
    return n;
}

Origin *origin_without(const Origin *o, u32 id)
{
    Origin *n = origin_new(o, NULL);
    for (int i = n->picks - 1; i >= 0; i--) if (n->pick[i].form == id) unpick(n, i);
    for (int i = 0; i < n->forms; i++) if (n->form[i].f->id == id) {
        form_free(n->form[i].f);
        memmove(n->form + i, n->form + i + 1, (size_t)(--n->forms - i) * sizeof *n->form);
        break;
    }
    return n;
}

Origin *origin_all(const Origin *o, u32 cp, u32 id)
{
    Origin *n = origin_new(o, NULL);
    for (int i = n->picks - 1; i >= 0; i--) if (letter_at(n, n->pick[i].at) == cp) unpick(n, i);
    for (int i = 0; i < n->forms; i++) if (n->form[i].f->cp == cp) n->form[i].all = n->form[i].f->id == id;
    return n;
}

Origin *origin_pick(const Origin *o, int at, u32 id)
{
    Origin *n = origin_new(o, NULL);
    const Form *f = id ? origin_variant(o, id) : NULL;
    u32 cp = letter_at(o, at);
    if (!cp || (id && (!f || f->cp != cp))) return n;          /* the text is not what it was when somebody chose it */
    int k = pick_at(n, at);
    if (k < n->picks && n->pick[k].at == at) unpick(n, k);
    if (origin_usual(n, cp) == id) return n;      /* as the others: there is nothing to say */
    n->pick = mem_realloc(n->pick, (size_t)(n->picks + 1) * sizeof *n->pick);
    memmove(n->pick + k + 1, n->pick + k, (size_t)(n->picks++ - k) * sizeof *n->pick);
    n->pick[k] = (Pick){ at, id };
    return n;
}
