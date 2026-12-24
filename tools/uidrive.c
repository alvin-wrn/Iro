/* uidrive <pid> <step>...: uses a running Iro without touching the real mouse, by
   sending messages to its window, and takes pictures of it even when covered.

     move x y | down x y | up x y | click x y | right x y | double x y
     drag x0 y0 x1 y1 | wheel x y notches | key vk | ctrl vk | type text | wait ms
     size w h | shot file.bmp | close                                         */
#include "core/str.h"
#include "platform/fs.h"
#include "platform/win.h"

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
        else if (!strcmp(a, "drag")) {
            int x1 = N(3), y1 = N(4);
            send(WM_MOUSEMOVE, 0, x, y);
            send(WM_LBUTTONDOWN, MK_LBUTTON, x, y);
            for (int k = 1; k <= 16; k++) send(WM_MOUSEMOVE, MK_LBUTTON, x + (x1 - x) * k / 16, y + (y1 - y) * k / 16);
            send(WM_LBUTTONUP, 0, x1, y1);
            i += 4;
        } else if (!strcmp(a, "wheel")) {
            send(WM_MOUSEMOVE, 0, x, y);
            send(WM_MOUSEWHEEL, (WPARAM)(DWORD)MAKELONG(0, (short)(N(3) * WHEEL_DELTA)), x, y);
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
            AttachThreadInput(me, them, FALSE);
            i++;
        }
        else if (!strcmp(a, "type")) { for (const char *p = argv[++i]; *p;) { PostMessageW(found, WM_CHAR, utf8_next(&p), 0); Sleep(15); } }
        else if (!strcmp(a, "wait")) { Sleep((DWORD)x); i++; }
        else if (!strcmp(a, "size")) { SetWindowPos(found, NULL, 0, 0, x, y, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); Sleep(80); i += 2; }
        else if (!strcmp(a, "shot")) { Sleep(150); if (shot(argv[++i])) return 1; }
        else if (!strcmp(a, "close")) PostMessageW(found, WM_CLOSE, 0, 0);
        else { fprintf(stderr, "unknown step: %s\n", a); return 1; }
    }
    return 0;
}
