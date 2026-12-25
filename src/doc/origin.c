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

Origin *origin_saying(const Origin *o, const char *text)
{
    Origin like = *o;
    if (!o->touches) return origin_new(o, text);
    const char *was = o->text ? o->text : "";
    int n = (int)strlen(was), *to = mem_alloc((size_t)(n + 1) * sizeof *to);
    still(was, text, to);
    like.touch = mem_alloc((size_t)o->touches * sizeof *like.touch);
    like.touches = 0;
    for (int i = 0; i < o->touches; i++) {
        int at = o->touch[i].at, k = 0;
        do k++; while (at + k < n && ((u8)was[at + k] & 0xC0) == 0x80);
        bool whole = at < n && to[at] >= 0;             /* all of its bytes, together */
        for (int q = 1; whole && q < k; q++) whole = to[at + q] == to[at] + q;
        if (whole) like.touch[like.touches++] = (Touch){ to[at], o->touch[i].r };
    }
    Origin *made = origin_new(&like, text);
    mem_free(like.touch);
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
    return o;
}

Origin *origin_ref(Origin *o) { if (o) InterlockedIncrement(&o->refs); return o; }

void origin_free(Origin *o)
{
    if (!o || InterlockedDecrement(&o->refs)) return;
    for (int i = 0; i < o->touches; i++) retouch_free(o->touch[i].r);
    mem_free(o->touch);
    mem_free(o->text);
    mem_free(o);
}

void origin_name(const Origin *o, char *out, size_t cap)
{
    if (o->kind == ORIGIN_IMAGE) {
        str_copy(out, cap, o->res);
        char *dot = strrchr(out, '.');
        if (dot && dot != out) *dot = 0;
        return;
    }
    const char *s = o->text ? o->text : "";
    while (*s == '\n' || *s == ' ') s++;
    char line[160];
    str_copy(line, sizeof line, s);
    line[strcspn(line, "\n")] = 0;
    str_copy(out, cap, line);
}
