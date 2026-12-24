#include "platform/resource.h"
#include "core/str.h"
#include "platform/win.h"

const char *resource_get(const char *name, size_t *n)
{
    wchar_t *w = utf8_to_wide(name);
    for (wchar_t *p = w; *p; p++) if (*p == '-') *p = '_';      /* names in a .rc have no hyphens */
    HRSRC r = FindResourceW(NULL, w, MAKEINTRESOURCEW(10));     /* RT_RCDATA */
    mem_free(w);
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    if (!g) return NULL;
    *n = SizeofResource(NULL, r);
    return LockResource(g);
}
