#include "platform/clipboard.h"
#include "core/str.h"
#include "platform/win.h"
#include <shellapi.h>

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

static UINT png(void) { static UINT id; if (!id) id = RegisterClipboardFormatW(L"PNG"); return id; }

bool clipboard_has_picture(void)
{
    return IsClipboardFormatAvailable(CF_HDROP) || IsClipboardFormatAvailable(png()) || IsClipboardFormatAvailable(CF_DIB);
}

static bool bytes(UINT format, u8 **data, size_t *n)
{
    HANDLE h = IsClipboardFormatAvailable(format) ? GetClipboardData(format) : NULL;
    const void *p = h ? GlobalLock(h) : NULL;
    if (!p) return false;
    *n = GlobalSize(h);
    *data = mem_alloc(*n + 1);
    memcpy(*data, p, *n);
    GlobalUnlock(h);
    return true;
}

ClipKind clipboard_picture(u8 **data, size_t *n)
{
    ClipKind k = CLIP_NONE;
    *data = NULL;
    *n = 0;
    if (!OpenClipboard(NULL)) return k;
    HDROP drop = IsClipboardFormatAvailable(CF_HDROP) ? GetClipboardData(CF_HDROP) : NULL;
    if (drop) {
        StrBuf b = { 0 };
        wchar_t w[1024];
        for (UINT i = 0, all = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0); i < all; i++) {
            if (!DragQueryFileW(drop, i, w, COUNT(w))) continue;
            char *s = wide_to_utf8(w);
            sb_add(&b, s, strlen(s) + 1);
            mem_free(s);
        }
        sb_add(&b, "", 1);
        *data = (u8 *)b.s;
        *n = b.n;
        k = CLIP_FILES;
    } else if (bytes(png(), data, n)) k = CLIP_PNG;
    else if (bytes(CF_DIBV5, data, n) || bytes(CF_DIB, data, n)) k = CLIP_DIB;
    CloseClipboard();
    return k;
}
