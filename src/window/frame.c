#include "window/frame.h"
#include "ui/theme.h"

typedef enum { SNAP_NONE, SNAP_MAX, SNAP_LEFT, SNAP_RIGHT, SNAP_TL, SNAP_TR, SNAP_BL, SNAP_BR } Snap;

static enum { IDLE, MOVING, RESIZING } doing;
static int edge;
static POINT from;              /* where the mouse was when it began */
static RECT start;              /* where the window was */
static bool moved, was_max;
static Snap snap;
static HWND ghost;
BOOL (WINAPI *frame_pointer)(POINT *) = GetCursorPos;

int frame_edge_at(HWND w, int x, int y, float scale)
{
    if (IsZoomed(w)) return 0;
    RECT r;
    GetClientRect(w, &r);
    int side = (int)(6 * scale), corner = (int)(14 * scale), e = 0;
    bool l = x < side, t = y < side, rr = x >= r.right - side, b = y >= r.bottom - side;
    if (!l && !t && !rr && !b) return 0;
    /* near a corner, a side counts as the corner */
    if (l || ((t || b) && x < corner)) e |= EDGE_LEFT;
    else if (rr || ((t || b) && x >= r.right - corner)) e |= EDGE_RIGHT;
    if (t || ((l || rr) && y < corner)) e |= EDGE_TOP;
    else if (b || ((l || rr) && y >= r.bottom - corner)) e |= EDGE_BOTTOM;
    return e;
}

LPCWSTR frame_edge_cursor(int e)
{
    if (e == (EDGE_LEFT | EDGE_TOP) || e == (EDGE_RIGHT | EDGE_BOTTOM)) return IDC_SIZENWSE;
    if (e == (EDGE_RIGHT | EDGE_TOP) || e == (EDGE_LEFT | EDGE_BOTTOM)) return IDC_SIZENESW;
    return e & (EDGE_LEFT | EDGE_RIGHT) ? IDC_SIZEWE : IDC_SIZENS;
}

bool frame_busy(void) { return doing != IDLE; }

static void begin(HWND w)
{
    frame_pointer(&from);
    GetWindowRect(w, &start);
    moved = false;
    snap = SNAP_NONE;
    SetCapture(w);
}

void frame_begin_move(HWND w)
{
    begin(w);
    was_max = IsZoomed(w);
    doing = MOVING;
}

void frame_begin_resize(HWND w, int e)
{
    begin(w);
    edge = e;
    doing = RESIZING;
}

/* ---- the preview of where the window would snap ---- */

static LRESULT CALLBACK ghost_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_ERASEBKGND) {
        RECT r;
        GetClientRect(h, &r);
        HBRUSH b = CreateSolidBrush(RGB(theme.accent >> 16 & 255, theme.accent >> 8 & 255, theme.accent & 255));
        FillRect((HDC)w, &r, b);
        DeleteObject(b);
        return 1;
    }
    return DefWindowProcW(h, m, w, l);
}

static void show_ghost(HWND w, const RECT *r)
{
    if (!r) { if (ghost) ShowWindow(ghost, SW_HIDE); return; }
    if (!ghost) {
        WNDCLASSEXW wc = { .cbSize = sizeof wc, .lpfnWndProc = ghost_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"IroSnap" };
        RegisterClassExW(&wc);
        ghost = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"IroSnap", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, wc.hInstance, NULL);
        SetLayeredWindowAttributes(ghost, 0, 56, LWA_ALPHA);
    }
    SetWindowPos(ghost, w, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static RECT snapped(Snap s, RECT a)
{
    LONG mx = (a.left + a.right) / 2, my = (a.top + a.bottom) / 2;
    if (s == SNAP_LEFT || s == SNAP_TL || s == SNAP_BL) a.right = mx;
    if (s == SNAP_RIGHT || s == SNAP_TR || s == SNAP_BR) a.left = mx;
    if (s == SNAP_TL || s == SNAP_TR) a.bottom = my;
    if (s == SNAP_BL || s == SNAP_BR) a.top = my;
    return a;
}

static Snap snap_at(POINT p, RECT *area)
{
    MONITORINFO mi = { .cbSize = sizeof mi };
    GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
    *area = mi.rcWork;
    RECT s = mi.rcMonitor;
    LONG third = (s.bottom - s.top) / 5;
    bool l = p.x <= s.left + 2, r = p.x >= s.right - 3;
    if (l || r) {
        if (p.y < s.top + third) return l ? SNAP_TL : SNAP_TR;
        if (p.y > s.bottom - third) return l ? SNAP_BL : SNAP_BR;
        return l ? SNAP_LEFT : SNAP_RIGHT;
    }
    return p.y <= s.top + 2 ? SNAP_MAX : SNAP_NONE;
}

/* ---- dragging ---- */

static void drag_move(HWND w, POINT p)
{
    if (was_max) {
        /* comes back to its size under the mouse, at the same place along the title */
        WINDOWPLACEMENT wp = { .length = sizeof wp };
        GetWindowPlacement(w, &wp);
        LONG nw = wp.rcNormalPosition.right - wp.rcNormalPosition.left, nh = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
        LONG off = (LONG)((i64)(from.x - start.left) * nw / imax(1, start.right - start.left));
        ShowWindow(w, SW_RESTORE);
        start = (RECT){ from.x - off, start.top, from.x - off + nw, start.top + nh };
        was_max = false;
    }
    SetWindowPos(w, NULL, start.left + p.x - from.x, start.top + p.y - from.y, start.right - start.left, start.bottom - start.top, SWP_NOZORDER | SWP_NOACTIVATE);
    RECT area;
    Snap s = snap_at(p, &area);
    if (s != snap) {
        RECT r = snapped(s, area);
        show_ghost(w, s ? &r : NULL);
        snap = s;
    }
}

void frame_drag(HWND w, SIZE least)
{
    POINT p;
    frame_pointer(&p);
    if (!moved && abs(p.x - from.x) < 4 && abs(p.y - from.y) < 4) return;
    moved = true;
    if (doing == MOVING) { drag_move(w, p); return; }
    RECT r = start;
    LONG dx = p.x - from.x, dy = p.y - from.y;
    if (edge & EDGE_LEFT) r.left = imin(r.left + dx, r.right - least.cx);
    if (edge & EDGE_RIGHT) r.right = imax(r.right + dx, r.left + least.cx);
    if (edge & EDGE_TOP) r.top = imin(r.top + dy, r.bottom - least.cy);
    if (edge & EDGE_BOTTOM) r.bottom = imax(r.bottom + dy, r.top + least.cy);
    SetWindowPos(w, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

void frame_end(HWND w, bool cancelled)
{
    int was = doing;
    doing = IDLE;               /* first: letting go of the mouse calls back here */
    if (GetCapture() == w) ReleaseCapture();
    show_ghost(w, NULL);
    if (!moved) return;
    if (cancelled) {
        SetWindowPos(w, NULL, start.left, start.top, start.right - start.left, start.bottom - start.top, SWP_NOZORDER | SWP_NOACTIVATE);
        return;
    }
    if (was != MOVING || !snap) return;
    POINT p;
    RECT area;
    frame_pointer(&p);
    if (snap_at(p, &area) == SNAP_MAX) {
        /* what it goes back to later is where it was, not under the edge of the screen */
        SetWindowPos(w, NULL, start.left, start.top, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE);
        ShowWindow(w, SW_MAXIMIZE);
        return;
    }
    RECT r = snapped(snap, area);
    SetWindowPos(w, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}
