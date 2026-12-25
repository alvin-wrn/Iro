/* uidrive <pid> <step>...: uses a running Iro without touching the real mouse, by
   sending messages to its window, and takes pictures of it even when covered.

     move x y | down x y | up x y | click x y | right x y | double x y
     drag x0 y0 x1 y1 | wheel x y notches | key vk | ctrl vk | type text | wait ms
     drop x y file | size w h | shot file.bmp | close
     hold s|c|a | let: Shift, Ctrl and Alt, or several, as in ca, are down for the steps between them
     rdrag x0 y0 x1 y1: with the right button; wdrag, and wdouble x y: with the wheel
     rlat x y px py n ms: as lat, but right clicks; the window may be covered, and has to draw with the processor
     still x y: a right click with the mouse already there, as a hand does it; no move goes before it
     lat x y px py n ms: clicks n times at x y, every ms, and says how long the
     pixel px py takes to change on the real screen (the window must be in sight) */
#include "core/str.h"
#include "platform/fs.h"
#include "platform/win.h"
#include <shlobj.h>

static HWND found;
static DWORD wanted;

static BOOL CALLBACK look(HWND h, LPARAM l)
{
    DWORD pid;
    wchar_t cls[32];
    (void)l;
    GetWindowThreadProcessId(h, &pid);
    GetClassNameW(h, cls, 32);
    if (pid == wanted && !wcscmp(cls, L"IroWindow")) found = h;
    return !found;
}

static void send(UINT m, WPARAM w, int x, int y) { PostMessageW(found, m, w, MAKELPARAM(x, y)); Sleep(35); }

static int shot(const char *path)
{
    RECT r;
    GetClientRect(found, &r);
    int w = r.right, h = r.bottom;
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    BITMAPINFO bi = { .bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
    void *px;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, NULL, 0);
    SelectObject(dc, bmp);
    PrintWindow(found, dc, 3);          /* PW_CLIENTONLY | PW_RENDERFULLCONTENT */
    GdiFlush();
    BITMAPFILEHEADER fh = { 0x4D42, (DWORD)(54 + w * h * 4), 0, 0, 54 };
    StrBuf b = { 0 };
    sb_add(&b, (char *)&fh, sizeof fh);
    sb_add(&b, (char *)&bi.bmiHeader, 40);
    sb_add(&b, px, (size_t)(w * h * 4));
    return fs_write(path, b.s, b.n) ? 0 : 1;
}

static COLORREF on_screen(HDC screen, HDC dc, u32 *px, POINT p)
{
    BitBlt(dc, 0, 0, 1, 1, screen, p.x, p.y, SRCCOPY);
    GdiFlush();
    return *px & 0xFFFFFF;
}

static void latency(int x, int y, int px, int py, int n, int every)
{
    LARGE_INTEGER f, a, b;
    POINT p = { px, py };
    ClientToScreen(found, &p);
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    BITMAPINFO bi = { .bmiHeader = { sizeof(BITMAPINFOHEADER), 1, -1, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
    u32 *bits;
    SelectObject(dc, CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0));
    QueryPerformanceFrequency(&f);
    /* what covers it would be measured instead */
    SetWindowPos(found, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    PostMessageW(found, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
    Sleep((DWORD)every);
    if (GetAncestor(WindowFromPoint(p), GA_ROOT) != found) printf("(covered) ");
    for (int i = 0; i < n; i++) {
        COLORREF was = on_screen(screen, dc, bits, p);
        double ms = 0;
        QueryPerformanceCounter(&a);
        /* the real mouse is elsewhere, and Windows says so after each false move */
        PostMessageW(found, WM_MOUSEMOVE, 0, MAKELPARAM(x + (i & 1), y));
        PostMessageW(found, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        PostMessageW(found, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
        for (bool same = true; same && ms < 1000;) {
            same = on_screen(screen, dc, bits, p) == was;
            QueryPerformanceCounter(&b);
            ms = (double)(b.QuadPart - a.QuadPart) * 1000 / (double)f.QuadPart;
        }
        printf("%.0f%s ", ms, ms < 1000 ? "" : GetAncestor(WindowFromPoint(p), GA_ROOT) != found ? "(covered)" : "(no change)");
        fflush(stdout);
        Sleep((DWORD)every);
    }
    SetWindowPos(found, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    puts("ms");
}

/* The same with right clicks, and nothing else said to the window: not even a picture is asked
   of it, for that wakes it up. Only with the processor can its pixels be read so. */
static void latency_right(int x, int y, int px, int py, int n, int every)
{
    LARGE_INTEGER f, a, b;
    HWND child = GetWindow(found, GW_CHILD);
    HDC from = GetDC(child ? child : found);
    QueryPerformanceFrequency(&f);
    for (int i = 0; i < n; i++) {
        double ms = 0;
        COLORREF was = GetPixel(from, px, py);
        PostMessageW(found, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(x, y));
        Sleep(60);
        QueryPerformanceCounter(&a);
        PostMessageW(found, WM_RBUTTONUP, 0, MAKELPARAM(x, y));
        while (GetPixel(from, px, py) == was && ms < 1000) {
            Sleep(1);
            QueryPerformanceCounter(&b);
            ms = (double)(b.QuadPart - a.QuadPart) * 1000 / (double)f.QuadPart;
        }
        if (ms < 1000) printf("%.0f ", ms); else printf("(never) ");
        PostMessageW(found, WM_KEYDOWN, VK_ESCAPE, 0);
        PostMessageW(found, WM_KEYUP, VK_ESCAPE, 0);
        Sleep((DWORD)every);
        PostMessageW(found, WM_MOUSEMOVE, 0, MAKELPARAM(x, y - 1 - i % 2));    /* so that the next one starts from what is seen */
        PostMessageW(found, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
        Sleep((DWORD)every);
    }
    puts("ms");
}
int main(int argc, char **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc < 3) return 1;
    wanted = (DWORD)atoi(argv[1]);
    for (int i = 0; i < 100 && !found; i++) { EnumWindows(look, 0); if (!found) Sleep(50); }
    if (!found) { fputs("no window\n", stderr); return 1; }
#define N(k) (i + (k) < argc ? atoi(argv[i + (k)]) : 0)
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        int x = N(1), y = N(2);
        if (!strcmp(a, "move")) { send(WM_MOUSEMOVE, 0, x, y); i += 2; }
        else if (!strcmp(a, "down")) { send(WM_MOUSEMOVE, 0, x, y); send(WM_LBUTTONDOWN, MK_LBUTTON, x, y); i += 2; }
        else if (!strcmp(a, "up")) { send(WM_MOUSEMOVE, MK_LBUTTON, x, y); send(WM_LBUTTONUP, 0, x, y); i += 2; }
        else if (!strcmp(a, "click")) { send(WM_MOUSEMOVE, 0, x, y); send(WM_LBUTTONDOWN, MK_LBUTTON, x, y); send(WM_LBUTTONUP, 0, x, y); i += 2; }
        else if (!strcmp(a, "double")) { for (int k = 0; k < 2; k++) { send(WM_LBUTTONDOWN, MK_LBUTTON, x, y); send(WM_LBUTTONUP, 0, x, y); } i += 2; }
        else if (!strcmp(a, "right")) { send(WM_MOUSEMOVE, 0, x, y); send(WM_RBUTTONDOWN, MK_RBUTTON, x, y); send(WM_RBUTTONUP, 0, x, y); i += 2; }
        else if (!strcmp(a, "still")) { send(WM_RBUTTONDOWN, MK_RBUTTON, x, y); send(WM_RBUTTONUP, 0, x, y); i += 2; }
        else if (!strcmp(a, "drag")) {
            int x1 = N(3), y1 = N(4);
            send(WM_MOUSEMOVE, 0, x, y);
            send(WM_LBUTTONDOWN, MK_LBUTTON, x, y);
            for (int k = 1; k <= 16; k++) send(WM_MOUSEMOVE, MK_LBUTTON, x + (x1 - x) * k / 16, y + (y1 - y) * k / 16);
            send(WM_LBUTTONUP, 0, x1, y1);
            i += 4;
        } else if (!strcmp(a, "wheel")) {
            /* the real mouse is elsewhere and Windows soon says so, unless the window has it captured */
            DWORD them = GetWindowThreadProcessId(found, NULL), me = GetCurrentThreadId();
            AttachThreadInput(me, them, TRUE);
            SetCapture(found);
            SendMessageW(found, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
            Sleep(35);
            SendMessageW(found, WM_MOUSEWHEEL, (WPARAM)(DWORD)MAKELONG(0, (short)(N(3) * WHEEL_DELTA)), MAKELPARAM(x, y));
            Sleep(60);
            ReleaseCapture();
            i += 3;
        } else if (!strcmp(a, "key")) { PostMessageW(found, WM_KEYDOWN, (WPARAM)x, 0); PostMessageW(found, WM_KEYUP, (WPARAM)x, 0); Sleep(40); i++; }
        else if (!strcmp(a, "ctrl")) {          /* a key with Ctrl, without pressing the real one */
            BYTE keys[256] = { 0 };
            DWORD them = GetWindowThreadProcessId(found, NULL), me = GetCurrentThreadId();
            AttachThreadInput(me, them, TRUE);
            keys[VK_CONTROL] = 0x80;
            SetKeyboardState(keys);
            PostMessageW(found, WM_KEYDOWN, (WPARAM)x, 0);
            Sleep(60);
            keys[VK_CONTROL] = 0;
            SetKeyboardState(keys);
            PostMessageW(found, WM_KEYUP, VK_CONTROL, 0);
            Sleep(30);
            AttachThreadInput(me, them, FALSE);
            i++;
        }
        else if (!strcmp(a, "type")) { for (const char *p = argv[++i]; *p;) { PostMessageW(found, WM_CHAR, utf8_next(&p), 0); Sleep(15); } }
        else if (!strcmp(a, "lat")) { latency(x, y, N(3), N(4), N(5), N(6)); i += 6; }
        else if (!strcmp(a, "rlat")) { latency_right(x, y, N(3), N(4), N(5), N(6)); i += 6; }
        else if (!strcmp(a, "wdrag")) {
            int x1 = N(3), y1 = N(4);
            send(WM_MOUSEMOVE, 0, x, y);
            send(WM_MBUTTONDOWN, MK_MBUTTON, x, y);
            for (int k = 1; k <= 16; k++) send(WM_MOUSEMOVE, MK_MBUTTON, x + (x1 - x) * k / 16, y + (y1 - y) * k / 16);
            send(WM_MBUTTONUP, 0, x1, y1);
            i += 4;
        }
        else if (!strcmp(a, "wdouble")) { for (int k = 0; k < 2; k++) { send(WM_MBUTTONDOWN, MK_MBUTTON, x, y); send(WM_MBUTTONUP, 0, x, y); } i += 2; }
        else if (!strcmp(a, "rdrag")) {
            int x1 = N(3), y1 = N(4);
            send(WM_MOUSEMOVE, 0, x, y);
            send(WM_RBUTTONDOWN, MK_RBUTTON, x, y);
            for (int k = 1; k <= 16; k++) send(WM_MOUSEMOVE, MK_RBUTTON, x + (x1 - x) * k / 16, y + (y1 - y) * k / 16);
            send(WM_RBUTTONUP, 0, x1, y1);
            i += 4;
        }
        else if (!strcmp(a, "drop")) {          /* drop x y file */
            wchar_t *w = utf8_to_wide(argv[i + 3]);
            size_t n = (wcslen(w) + 2) * 2;
            HGLOBAL g = GlobalAlloc(GHND, sizeof(DROPFILES) + n);
            DROPFILES *d = GlobalLock(g);
            *d = (DROPFILES){ .pFiles = sizeof *d, .pt = { x, y }, .fWide = TRUE };
            memcpy(d + 1, w, n - 2);
            GlobalUnlock(g);
            PostMessageW(found, WM_DROPFILES, (WPARAM)g, 0);
            Sleep(400);
            i += 3;
        }
        else if (!strcmp(a, "hold") || !strcmp(a, "let")) {
            BYTE keys[256] = { 0 };
            DWORD them = GetWindowThreadProcessId(found, NULL), me = GetCurrentThreadId();
            Sleep(60);
            AttachThreadInput(me, them, TRUE);
            if (*a == 'h') { const char *k = argv[++i]; for (; *k; k++) keys[*k == 's' ? VK_SHIFT : *k == 'c' ? VK_CONTROL : VK_MENU] = 0x80; }
            SetKeyboardState(keys);
        }
        else if (!strcmp(a, "wait")) { Sleep((DWORD)x); i++; }
        else if (!strcmp(a, "size")) { SetWindowPos(found, NULL, 0, 0, x, y, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); Sleep(80); i += 2; }
        else if (!strcmp(a, "shot")) { Sleep(150); if (shot(argv[++i])) return 1; }
        else if (!strcmp(a, "close")) PostMessageW(found, WM_CLOSE, 0, 0);
        else { fprintf(stderr, "unknown step: %s\n", a); return 1; }
    }
    return 0;
}
