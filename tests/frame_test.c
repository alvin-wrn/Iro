/* Moves and resizes a real window with a mouse of its own. */
#include "test.h"
#include "window/frame.h"

static POINT mouse;
static BOOL WINAPI pointer(POINT *p) { *p = mouse; return TRUE; }

static RECT rect_of(HWND w) { RECT r; GetWindowRect(w, &r); return r; }
static bool is(HWND w, int x, int y, int cx, int cy) { RECT r = rect_of(w); return r.left == x && r.top == y && r.right - r.left == cx && r.bottom - r.top == cy; }

static void drag(HWND w, int dx, int dy, bool cancel)
{
    const SIZE least = { 200, 150 };
    POINT from = mouse;
    for (int i = 1; i <= 5; i++) { mouse = (POINT){ from.x + dx * i / 5, from.y + dy * i / 5 }; frame_drag(w, least); }
    frame_end(w, cancel);
}

int main(void)
{
    frame_pointer = pointer;
    WNDCLASSEXW wc = { .cbSize = sizeof wc, .lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"IroTest" };
    RegisterClassExW(&wc);
    HWND w = CreateWindowExW(WS_EX_NOACTIVATE, L"IroTest", L"", WS_POPUP, 200, 200, 400, 300, NULL, NULL, wc.hInstance, NULL);

    CHECK(frame_edge_at(w, 200, 150, 1) == 0);
    CHECK(frame_edge_at(w, 1, 150, 1) == EDGE_LEFT && frame_edge_at(w, 399, 150, 1) == EDGE_RIGHT);
    CHECK(frame_edge_at(w, 200, 1, 1) == EDGE_TOP && frame_edge_at(w, 200, 299, 1) == EDGE_BOTTOM);
    CHECK(frame_edge_at(w, 1, 1, 1) == (EDGE_LEFT | EDGE_TOP) && frame_edge_at(w, 399, 299, 1) == (EDGE_RIGHT | EDGE_BOTTOM));
    CHECK(frame_edge_at(w, 399, 1, 1) == (EDGE_RIGHT | EDGE_TOP) && frame_edge_at(w, 1, 299, 1) == (EDGE_LEFT | EDGE_BOTTOM));
    CHECK(frame_edge_at(w, 10, 1, 1) == (EDGE_LEFT | EDGE_TOP));    /* near the corner is the corner */

    mouse = (POINT){ 300, 210 };
    frame_begin_move(w);
    CHECK(frame_busy());
    drag(w, 50, 40, false);
    CHECK(!frame_busy() && is(w, 250, 240, 400, 300));
    mouse = (POINT){ 300, 250 };
    frame_begin_move(w);
    drag(w, 100, 100, true);                        /* Escape */
    CHECK(is(w, 250, 240, 400, 300));

    static const struct { int edge, dx, dy, x, y, w, h; } t[] = {
        { EDGE_RIGHT, 40, 99, 250, 240, 440, 300 }, { EDGE_LEFT, 40, 99, 290, 240, 400, 300 },
        { EDGE_BOTTOM, 99, 30, 290, 240, 400, 330 }, { EDGE_TOP, 99, 30, 290, 270, 400, 300 },
        { EDGE_LEFT | EDGE_TOP, -10, -20, 280, 250, 410, 320 }, { EDGE_RIGHT | EDGE_BOTTOM, -10, -20, 280, 250, 400, 300 },
        { EDGE_RIGHT | EDGE_TOP, 10, 20, 280, 270, 410, 280 }, { EDGE_LEFT | EDGE_BOTTOM, 10, 20, 290, 270, 400, 300 },
        /* the least size stops the edge that moves, never the other */
        { EDGE_LEFT, 900, 0, 490, 270, 200, 300 }, { EDGE_TOP, 0, 900, 490, 420, 200, 150 },
    };
    for (int i = 0; i < COUNT(t); i++) {
        mouse = (POINT){ 600, 400 };
        frame_begin_resize(w, t[i].edge);
        drag(w, t[i].dx, t[i].dy, false);
        CHECK(is(w, t[i].x, t[i].y, t[i].w, t[i].h));
    }

    /* let go at the left edge of the screen: half of it */
    MONITORINFO mi = { .cbSize = sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY), &mi);
    int middle = (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2;
    mouse = (POINT){ 600, middle };
    frame_begin_move(w);
    drag(w, mi.rcMonitor.left - 600, 0, false);
    CHECK(is(w, mi.rcWork.left, mi.rcWork.top, (mi.rcWork.right - mi.rcWork.left) / 2, mi.rcWork.bottom - mi.rcWork.top));
    DestroyWindow(w);
    return REPORT("frame");
}
