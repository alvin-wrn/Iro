#include "ui/typing.h"
#include "platform/clipboard.h"
#include "platform/win.h"
#include "ui/ui.h"

static struct { int from, to; Span by; } grip;

bool typing_sides(Editing *e)
{
    bool any = false;
    for (int way = 0; way < 2; way++)
        while (ui_key_hit(way ? VK_RIGHT : VK_LEFT)) {
            for (int i = 0; i < e->c.n; i++) {
                Caret *c = &e->c.v[i];
                if (c->at != c->mark && !in.shift && !in.ctrl) c->at = way ? caret_to(*c) : caret_from(*c);     /* first of all, out of it */
                else c->at = way ? editing_ahead(e, c->at, in.ctrl) : editing_back(e, c->at, in.ctrl);
                if (!in.shift) c->mark = c->at;
                c->goal = -1;
            }
            editing_tidy(e);
            any = true;
        }
    return any;
}

static bool erase(Editing *e, int (*to)(const Editing *, int, bool))
{
    if (!editing_some(e)) {
        for (int i = 0; i < e->c.n; i++) e->c.v[i].mark = to(e, e->c.v[i].at, in.ctrl);
        editing_tidy(e);
    }
    if (!editing_some(e)) return false;
    editing_insert(e, "");
    return true;
}

static bool copy(const Editing *e)
{
    if (!editing_some(e)) return false;
    char *s = editing_chosen(e);
    clipboard_set(s);
    mem_free(s);
    return true;
}

static bool insert(Editing *e, const char *s, bool lines)
{
    char *own = mem_strdup(s);
    if (!lines) {                       /* in one line: what is around it goes, and what is inside is a blank */
        size_t n = strlen(own);
        while (n && (u8)own[n - 1] < 0x20) own[--n] = 0;
        for (char *p = own; *p; p++) if ((u8)*p < 0x20) *p = ' ';
    }
    bool any = *own != 0;
    if (any) editing_insert(e, own);
    mem_free(own);
    return any;
}

static bool paste(Editing *e, bool lines)
{
    char *t = clipboard_get();
    bool any = t && insert(e, t, lines);
    mem_free(t);
    return any;
}

bool typing_edit(Editing *e, bool lines)
{
    bool any = false, alone = in.ctrl && !in.alt;
    while (ui_key_hit(VK_BACK)) any |= erase(e, editing_back);
    while (ui_key_hit(VK_DELETE)) {
        if (in.shift && !in.ctrl && copy(e)) { editing_insert(e, ""); any = true; }
        else any |= erase(e, editing_ahead);
    }
    while (ui_key_hit(VK_INSERT)) { if (in.ctrl) copy(e); else if (in.shift) any |= paste(e, lines); }
    if (alone) {
        if (ui_key_hit('A')) editing_put(e, e->n, 0);
        while (ui_key_hit('D')) editing_next(e);
        if (in.shift && ui_key_hit('L')) for (int i = 0; i < 1000 && editing_next(e); i++) { }
        if (ui_key_hit('C')) copy(e);
        if (ui_key_hit('X') && copy(e)) { editing_insert(e, ""); any = true; }
        while (ui_key_hit('V')) any |= paste(e, lines);
        while (ui_key_hit('Z')) any |= in.shift ? editing_redo(e) : editing_undo(e);
        while (ui_key_hit('Y')) any |= editing_redo(e);
    } else if (in.text[0]) any |= insert(e, in.text, lines);
    in.text[0] = 0;
    return any;
}

void typing_press(Editing *e, int at, int clicks)
{
    grip.by = clicks == 2 ? SPAN_WORD : clicks == 3 ? SPAN_LINE : SPAN_PLACE;
    if (grip.by == SPAN_PLACE && in.shift) {
        grip.from = grip.to = editing_main(e)->mark;
        typing_reach(e, at);
        return;
    }
    editing_span(e, at, grip.by, &grip.from, &grip.to);
    editing_put(e, grip.to, grip.from);
}

void typing_reach(Editing *e, int at)
{
    int a, b;
    editing_span(e, at, grip.by, &a, &b);
    *editing_main(e) = b > grip.to || (b == grip.to && a >= grip.from) ? (Caret){ b, grip.from, -1 } : (Caret){ a, grip.to, -1 };
}

void typing_also(Editing *e, int at)
{
    editing_also(e, at);
    grip.by = SPAN_PLACE;
    grip.from = grip.to = editing_main(e)->mark;
}
