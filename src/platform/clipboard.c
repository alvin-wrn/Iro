#include "platform/clipboard.h"
#include "core/str.h"
#include "platform/win.h"

char *clipboard_get(void)
{
    char *s = NULL;
    if (!OpenClipboard(NULL)) return NULL;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *w = h ? GlobalLock(h) : NULL;
    if (w) {
        s = wide_to_utf8(w);
        GlobalUnlock(h);
    }
    CloseClipboard();
    return s;
}

void clipboard_set(const char *s)
{
    wchar_t *w = utf8_to_wide(s);
    size_t n = (wcslen(w) + 1) * sizeof *w;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n);
    void *p = g ? GlobalLock(g) : NULL;
    if (p) {
        memcpy(p, w, n);
        GlobalUnlock(g);
        bool given = false;
        if (OpenClipboard(GetActiveWindow())) {
            EmptyClipboard();
            given = SetClipboardData(CF_UNICODETEXT, g) != NULL;
            CloseClipboard();
        }
        if (!given) GlobalFree(g);
    }
    mem_free(w);
}
