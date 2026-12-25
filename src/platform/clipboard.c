#include "platform/clipboard.h"
#include "core/str.h"
#include "platform/win.h"
#include <shellapi.h>

static bool alone;
static char *own;

void clipboard_private(void) { alone = true; }

char *clipboard_get(void)
{
    if (alone) return own ? mem_strdup(own) : NULL;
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
    if (alone) { char *t = mem_strdup(s); mem_free(own); own = t; return; }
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

void clipboard_set_picture(const u32 *px, int w, int h)
{
    size_t row = (size_t)w * 4;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPV5HEADER) + row * (size_t)h);
    u8 *p = g ? GlobalLock(g) : NULL;
    if (!p) { if (g) GlobalFree(g); return; }
    BITMAPV5HEADER v = { .bV5Size = sizeof v, .bV5Width = w, .bV5Height = h, .bV5Planes = 1, .bV5BitCount = 32, .bV5Compression = BI_BITFIELDS,
                         .bV5SizeImage = (DWORD)(row * (size_t)h), .bV5RedMask = 0xFF0000, .bV5GreenMask = 0xFF00, .bV5BlueMask = 0xFF, .bV5AlphaMask = 0xFF000000,
                         .bV5CSType = 0x73524742 /* sRGB */, .bV5Intent = LCS_GM_IMAGES };
    memcpy(p, &v, sizeof v);
    for (int y = 0; y < h; y++) {
        u32 *o = (u32 *)(void *)(p + sizeof v + row * (size_t)y);
        for (int x = 0; x < w; x++) {           /* there it is not premultiplied */
            u32 c = px[(size_t)(h - 1 - y) * (size_t)w + (size_t)x], a = c >> 24, out = a << 24;
            for (int s = 0; a && s < 24; s += 8) { u32 q = ((c >> s & 255) * 255 + a / 2) / a; out |= (q > 255 ? 255 : q) << s; }
            o[x] = out;
        }
    }
    GlobalUnlock(g);
    bool given = false;
    if (OpenClipboard(GetActiveWindow())) {
        EmptyClipboard();
        given = SetClipboardData(CF_DIBV5, g) != NULL;
        CloseClipboard();
    }
    if (!given) GlobalFree(g);
}