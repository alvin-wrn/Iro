#include "window/window.h"
#include "core/str.h"
#include "platform/clock.h"
#include "render/device.h"
#include "ui/ui.h"
#include "window/frame.h"
#include "window/pen.h"
#include <dwmapi.h>
#include <shellapi.h>

#define WM_WAKE (WM_APP + 1)

static HWND hwnd;
static const WindowEvents *events;
static float scale = 1;
static int min_w, min_h;
static bool active, quit, tracking;
static HANDLE timer;
static double last_input;
static LPCWSTR shape;
static u16 half;                /* the first part of a character that comes in two */

static int px(int v) { return (int)((float)v * scale + .5f); }

static void set_cursor(LPCWSTR s)
{
    shape = s;
    SetCursor(s ? LoadCursorW(NULL, s) : NULL);
}

static void use_ui_cursor(void)
{
    static const LPCWSTR map[] = { IDC_ARROW, IDC_HAND, IDC_IBEAM, IDC_SIZEWE, IDC_SIZENS, IDC_CROSS, IDC_SIZEALL, NULL, IDC_SIZENWSE, IDC_SIZENESW };
    if (!frame_busy()) set_cursor(map[ui_cursor()]);
}

static bool down(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }
static void mods(void) { ui_mods(down(VK_SHIFT), down(VK_CONTROL), down(VK_MENU)); }

static void button(int b, bool press, LPARAM l)
{
    /* two quick presses at the same place are a double click */
    static DWORD last;
    static int lx, ly, lb = -1, count;
    int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
    mods();
    ui_mouse_move((float)x, (float)y);
    if (press) {
        DWORD t = (DWORD)GetMessageTime();
        bool near_ = abs(x - lx) <= px(4) && abs(y - ly) <= px(4);
        count = b == lb && near_ && t - last <= GetDoubleClickTime() ? count % 2 + 1 : 1;
        last = t; lx = x; ly = y; lb = b;
        SetCapture(hwnd);
        pen_is_it(&in.pressure, &in.eraser);
    }
    ui_mouse_button(b, press, count);
    if (!press && !in.down[0] && !in.down[1] && !in.down[2] && !frame_busy() && GetCapture() == hwnd) ReleaseCapture();
    ui_frame(false);            /* now: a press and its release may come together */
    use_ui_cursor();
}

static void moved(LPARAM l)
{
    int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
    if (!tracking) {
        TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, hwnd, 0 };
        tracking = TrackMouseEvent(&t) != 0;
    }
    if (frame_busy()) { frame_drag(hwnd, (SIZE){ px(min_w), px(min_h) }); return; }
    bool dragging = in.down[0] || in.down[1] || in.down[2];
    int e = dragging ? 0 : frame_edge_at(hwnd, x, y, scale);
    if (e) { ui_mouse_leave(); set_cursor(frame_edge_cursor(e)); return; }
    mods();
    float pressure;
    bool eraser;
    if (!pen_is_it(&pressure, &eraser)) ui_mouse_trail((float)x, (float)y, 1, false);
    ui_mouse_move((float)x, (float)y);
}

static void dropped(HDROP d)
{
    StrBuf b = { 0 };
    POINT at = { 0 };
    wchar_t w[1024];
    DragQueryPoint(d, &at);
    for (UINT i = 0, all = DragQueryFileW(d, 0xFFFFFFFF, NULL, 0); i < all; i++) {
        if (!DragQueryFileW(d, i, w, COUNT(w))) continue;
        char *s = wide_to_utf8(w);
        sb_add(&b, s, strlen(s) + 1);
        mem_free(s);
    }
    DragFinish(d);
    sb_add(&b, "", 1);
    SetForegroundWindow(hwnd);
    events->dropped(b.s, (float)at.x, (float)at.y);
    sb_free(&b);
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_NCCALCSIZE: {
        if (!w) break;
        /* everything is client area; maximised, exactly the free part of the screen */
        RECT *r = &((NCCALCSIZE_PARAMS *)l)->rgrc[0];
        if (IsZoomed(h)) {
            MONITORINFO mi = { .cbSize = sizeof mi };
            GetMonitorInfoW(MonitorFromRect(r, MONITOR_DEFAULTTONEAREST), &mi);
            *r = mi.rcWork;
            APPBARDATA bar = { .cbSize = sizeof bar };
            if (SHAppBarMessage(ABM_GETSTATE, &bar) & ABS_AUTOHIDE) r->bottom -= 1;     /* so that the bar can still come up */
        }
        return 0;
    }
    case WM_NCHITTEST: return HTCLIENT;
    case WM_NCACTIVATE: return DefWindowProcW(h, m, w, -1);     /* do not paint a title */
    case WM_NCPAINT: return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(h, NULL); return 0;
    case WM_ACTIVATE:
        active = LOWORD(w) != WA_INACTIVE;
        if (!active) ui_mods(false, false, false);
        ui_dirty_all();
        return 0;
    case WM_SIZE:
        if (w == SIZE_MINIMIZED) return 0;
        events->resized(LOWORD(l), HIWORD(l));
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)l)->ptMinTrackSize = (POINT){ px(min_w), px(min_h) };
        return 0;
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)l;
        scale = (float)HIWORD(w) / 96;
        events->scaled(scale);
        if (!frame_busy()) SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(l) != HTCLIENT) break;
        SetCursor(shape ? LoadCursorW(NULL, shape) : NULL);
        return TRUE;
    case WM_POINTERDOWN: case WM_POINTERUPDATE: pen_message(h, w); break;       /* and then they become those of a mouse */
    case 0x02CC: return 0x10009;            /* WM_TABLET_QUERYSYSTEMGESTURESTATUS: pressing and waiting is not a right click, nor are there flicks */
    case WM_MOUSEMOVE: moved(l); return 0;
    case WM_MOUSELEAVE: tracking = false; if (!GetCapture()) ui_mouse_leave(); return 0;
    case WM_LBUTTONDOWN: {
        int e = frame_edge_at(h, GET_X_LPARAM(l), GET_Y_LPARAM(l), scale);
        if (e) frame_begin_resize(h, e); else button(MOUSE_LEFT, true, l);
        return 0;
    }
    case WM_LBUTTONUP:
        if (frame_busy()) { frame_end(h, false); if (in.down[0]) ui_cancel(); }
        else button(MOUSE_LEFT, false, l);
        return 0;
    case WM_RBUTTONDOWN: button(MOUSE_RIGHT, true, l); return 0;
    case WM_RBUTTONUP: button(MOUSE_RIGHT, false, l); return 0;
    case WM_MBUTTONDOWN: button(MOUSE_MIDDLE, true, l); return 0;
    case WM_MBUTTONUP: button(MOUSE_MIDDLE, false, l); return 0;
    case WM_CAPTURECHANGED:
        if ((HWND)l == h) return 0;
        if (frame_busy()) frame_end(h, false);
        if (in.down[0] || in.down[1] || in.down[2]) ui_cancel();
        return 0;
    case WM_MOUSEWHEEL: mods(); ui_mouse_wheel((float)GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA); return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        mods();
        if (w == VK_ESCAPE && frame_busy()) { frame_end(h, true); ui_cancel(); return 0; }
        events->key((int)w);
        ui_frame(false);
        if (m == WM_SYSKEYDOWN) break;
        return 0;
    case WM_KEYUP: case WM_SYSKEYUP:
        mods();
        events->key_up((int)w);
        if (m == WM_SYSKEYUP) break;
        return 0;
    case WM_SYSCOMMAND:         /* Alt alone goes with the mouse here: it opens no menu */
        if ((w & 0xFFF0) == SC_KEYMENU && !l) return 0;
        break;
    case WM_CHAR:
        if (w >= 0xD800 && w < 0xDC00) half = (u16)w;
        else if (w >= 0xDC00 && w < 0xE000 && half) { ui_char(0x10000 + ((u32)(half - 0xD800) << 10) + (u32)(w - 0xDC00)); half = 0; }
        else if (w >= 32 && w != 127) ui_char((u32)w);
        ui_frame(false);
        return 0;
    case WM_POWERBROADCAST:
        if (w == PBT_APMPOWERSTATUSCHANGE || w == PBT_APMRESUMEAUTOMATIC) events->surroundings();
        return TRUE;
    case WM_DISPLAYCHANGE: ui_redraw_all(); events->surroundings(); return 0;
    case WM_MOVE: {
        static HMONITOR on;
        HMONITOR m_ = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
        if (on && on != m_) events->surroundings();
        on = m_;
        return 0;
    }
    case WM_WAKE: events->tick(); return 0;
    case WM_DROPFILES: dropped((HDROP)w); return 0;
    case WM_CLOSE: if (events->closing()) DestroyWindow(h); return 0;
    case WM_QUERYENDSESSION: events->closing(); return TRUE;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

HWND window_create(const WindowEvents *ev, Placement p, int mw, int mh)
{
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc = {
        .cbSize = sizeof wc, .lpfnWndProc = proc, .hInstance = inst, .lpszClassName = L"IroWindow",
        .hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)), .hCursor = NULL,
    };
    RegisterClassExW(&wc);
    events = ev;
    min_w = mw;
    min_h = mh;
    timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    POINT at = { p.x + p.w / 2, p.y + p.h / 2 };
    HMONITOR mon = p.w ? MonitorFromPoint(at, MONITOR_DEFAULTTONULL) : NULL;
    bool placed = mon != NULL;
    if (!mon) mon = MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = { .cbSize = sizeof mi };
    GetMonitorInfoW(mon, &mi);
    /* the size in pixels depends on the screen, so it is created there and then measured */
    hwnd = CreateWindowExW(0, wc.lpszClassName, L"Iro", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, mi.rcWork.left, mi.rcWork.top, 100, 100, NULL, NULL, inst, NULL);
    scale = (float)GetDpiForWindow(hwnd) / 96;
    int w = p.w, h = p.h;
    if (!placed) {
        w = imin(px(w ? w : 1280), mi.rcWork.right - mi.rcWork.left);
        h = imin(px(h ? h : 800), mi.rcWork.bottom - mi.rcWork.top);
        p.x = (mi.rcWork.left + mi.rcWork.right - w) / 2;
        p.y = (mi.rcWork.top + mi.rcWork.bottom - h) / 2;
    }
    BOOL dark = TRUE;
    DWORD none = 0xFFFFFFFE, round = 2;     /* DWMWA_COLOR_NONE, DWMWCP_ROUND: Windows 11 */
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof dark);
    DwmSetWindowAttribute(hwnd, 34, &none, sizeof none);
    DwmSetWindowAttribute(hwnd, 33, &round, sizeof round);
    SetWindowPos(hwnd, NULL, p.x, p.y, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (events->dropped) DragAcceptFiles(hwnd, TRUE);
    return hwnd;
}

void window_show(bool maximized)
{
    STARTUPINFOW si;
    GetStartupInfoW(&si);
    bool quiet = (si.dwFlags & STARTF_USESHOWWINDOW) && (si.wShowWindow == SW_SHOWNOACTIVATE || si.wShowWindow == SW_SHOWMINNOACTIVE);
    ShowWindow(hwnd, maximized ? SW_SHOWMAXIMIZED : quiet ? SW_SHOWNOACTIVATE : SW_SHOWNORMAL);
    if (!quiet) SetForegroundWindow(hwnd);
}

HWND window_handle(void) { return hwnd; }
float window_scale(void) { return scale; }
void window_wake(void) { PostMessageW(hwnd, WM_WAKE, 0, 0); }
void window_set_min(int w, int h) { min_w = w; min_h = h; }

void window_resize_centered(int w, int h)
{
    MONITORINFO mi = { .cbSize = sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    RECT a = mi.rcWork;
    w = imin(px(w), a.right - a.left);
    h = imin(px(h), a.bottom - a.top);
    SetWindowPos(hwnd, NULL, (a.left + a.right - w) / 2, (a.top + a.bottom - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

Placement window_placement(void)
{
    WINDOWPLACEMENT wp = { .length = sizeof wp };
    GetWindowPlacement(hwnd, &wp);
    RECT r = wp.rcNormalPosition;
    if (wp.showCmd == SW_SHOWNORMAL) GetWindowRect(hwnd, &r);
    return (Placement){ r.left, r.top, r.right - r.left, r.bottom - r.top, IsZoomed(hwnd) || (wp.flags & WPF_RESTORETOMAXIMIZED) };
}

void window_begin_move(void) { frame_begin_move(hwnd); }
void window_toggle_maximized(void) { ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); }
void window_minimize(void) { ShowWindow(hwnd, SW_MINIMIZE); }
void window_close(void) { PostMessageW(hwnd, WM_CLOSE, 0, 0); }
bool window_is_maximized(void) { return IsZoomed(hwnd); }
bool window_is_minimized(void) { return IsIconic(hwnd); }
bool window_is_active(void) { return active; }

double window_last_input(void) { return last_input; }

int window_refresh_rate(void)
{
    static double when;
    static int hz = 60;
    double t = (double)GetTickCount64();
    if (!when || t - when > 2000) {
        MONITORINFOEXW mi = { .cbSize = sizeof mi };
        DEVMODEW dm = { .dmSize = sizeof dm };
        when = t;
        if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), (MONITORINFO *)&mi)
            && EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) hz = (int)dm.dmDisplayFrequency;
    }
    return hz;
}

bool window_pump(double wait)
{
    MSG m;
    if (wait != 0) {
        DWORD n = 0, ms = INFINITE;
        if (wait > 0 && timer) {
            LARGE_INTEGER due = { .QuadPart = -(LONGLONG)(wait * 1e7) - 1 };
            if (SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) n = 1;
        }
        if (wait > 0 && !n) ms = (DWORD)(wait * 1000) + 1;
        MsgWaitForMultipleObjectsEx(n, &timer, ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) { quit = true; break; }
        if ((m.message >= WM_MOUSEFIRST && m.message <= WM_MOUSELAST) || (m.message >= WM_KEYFIRST && m.message <= WM_KEYLAST)) last_input = clock_now();
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (!quit && in.inside) use_ui_cursor();
    return !quit;
}
