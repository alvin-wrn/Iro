#include "doc/origin.h"
#include "core/str.h"
#include "platform/win.h"

Origin *origin_new(const Origin *like, const char *text)
{
    Origin *o = mem_alloc(sizeof *o);
    *o = *like;
    o->refs = 1;
    if (!text) text = like->text;
    o->text = text ? mem_strdup(text) : NULL;
    return o;
}

Origin *origin_ref(Origin *o) { if (o) InterlockedIncrement(&o->refs); return o; }

void origin_free(Origin *o)
{
    if (!o || InterlockedDecrement(&o->refs)) return;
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
