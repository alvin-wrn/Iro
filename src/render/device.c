#include "render/device.h"
#include "gfx/atlas.h"
#include "jobs/jobs.h"
#include "render/cpu/cpu.h"
#include "platform/clock.h"
#include "render/d3d11/d3d11_backend.h"

#define AWAKE .1                /* seconds between two touches */

static HWND window, surface;            /* each renderer draws on its own child window */
static Renderer *now;
static int width = 1, height = 1;
static RenderMode mode, active = MODE_CPU;
static RenderWhy why = WHY_STARTING;
static Adapters cards;
static bool known, broken[MODE_COUNT];
static void (*on_change)(void);
static ScreenCard screen;
static bool other;              /* the card that draws is not the one of the screen */
static u32 request;                     /* an answer to an old question is thrown away */

/* The surface takes no input: everything goes to the window below. */
static LRESULT CALLBACK surface_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        EndPaint(h, &ps);
        if (h == surface && on_change) on_change();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static HWND new_surface(void)
{
    static bool done;
    HINSTANCE inst = GetModuleHandleW(NULL);
    if (!done) {
        WNDCLASSEXW wc = { .cbSize = sizeof wc, .lpfnWndProc = surface_proc, .hInstance = inst, .lpszClassName = L"IroSurface" };
        RegisterClassExW(&wc);
        done = true;
    }
    return CreateWindowExW(WS_EX_NOPARENTNOTIFY, L"IroSurface", L"", WS_CHILD | WS_DISABLED, 0, 0, width, height, window, NULL, inst, NULL);
}

static void install(HWND s, Renderer *r, RenderMode m)
{
    HWND old_surface = surface;
    Renderer *old = now;
    surface = s;
    now = r;
    active = m;
    now->resize(now, width, height);
    texture_new_epoch();
    atlas_mark_all_dirty();
    if (on_change) on_change();         /* draws before the old one goes, so nothing blinks */
    SetWindowPos(surface, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
    if (old) old->destroy(old);
    if (old_surface) DestroyWindow(old_surface);
}

static void use_cpu(void)
{
    if (now && active == MODE_CPU) return;
    HWND s = new_surface();
    install(s, cpu_renderer_new(s), MODE_CPU);
}

typedef struct { u32 id; RenderMode m; bool other; LUID luid; GpuDevice *dev; bool look; Adapters found; } Request;

static void decide(void);

static void gpu_ready(void *arg)
{
    Request *q = arg;
    if (q->id != request || !window) gpu_device_free(q->dev);
    else {
        HWND s = q->dev ? new_surface() : NULL;
        Renderer *r = s ? d3d11_renderer_new(q->dev, s, width, height, q->other) : NULL;
        if (r) { other = q->other; install(s, r, q->m); }
        else {
            if (s) DestroyWindow(s);
            broken[q->m] = true;
            decide();
        }
    }
    mem_free(q);
}

static void open_gpu(void *arg)
{
    Request *q = arg;
    q->dev = gpu_device_new(q->luid);
    jobs_to_ui(gpu_ready, q);
}

static void decide(void)
{
    if (!known) return;
    const Adapter *d = broken[MODE_DEDICATED] ? NULL : adapters_get(&cards, true);
    const Adapter *i = broken[MODE_INTEGRATED] ? NULL : adapters_get(&cards, false);
    LUID luid;
    screen = SCREEN_UNKNOWN;
    if (adapters_of_window(window, &luid))
        for (int k = 0; k < cards.n; k++)
            if (cards.v[k].luid.LowPart == luid.LowPart && cards.v[k].luid.HighPart == luid.HighPart) screen = cards.v[k].dedicated ? SCREEN_DEDICATED : SCREEN_INTEGRATED;
    RenderMode want = policy_choose(mode, d != NULL, i != NULL, screen, power_now(), GetSystemMetrics(SM_REMOTESESSION) != 0, &why);
    if (want == MODE_CPU && cards.n && why == WHY_NO_GPU) why = WHY_FAILED;
    request++;
    bool far_ = (want == MODE_DEDICATED && screen == SCREEN_INTEGRATED) || (want == MODE_INTEGRATED && screen == SCREEN_DEDICATED);
    if (want == active && (want == MODE_CPU || far_ == other)) { if (on_change) on_change(); return; }
    if (want == MODE_CPU) { use_cpu(); return; }
    Request *q = mem_alloc(sizeof *q);
    q->id = request;
    q->m = want;
    q->other = far_;
    q->luid = (want == MODE_DEDICATED ? d : i)->luid;
    jobs_run_blocking(open_gpu, q);
}

static void cards_found(void *arg)
{
    cards = *(Adapters *)arg;
    mem_free(arg);
    known = true;
    if (window) decide();
}

static void look_for_cards(void *arg)
{
    adapters_find(arg);
    jobs_to_ui(cards_found, arg);
}

void device_start(HWND w, RenderMode m, void (*changed)(void))
{
    RECT rc;
    window = w;
    mode = m;
    GetClientRect(w, &rc);
    width = imax(1, rc.right);
    height = imax(1, rc.bottom);
    use_cpu();
    on_change = changed;
    jobs_run_blocking(look_for_cards, mem_alloc(sizeof(Adapters)));
}

void device_stop(void)
{
    window = NULL;
    on_change = NULL;
    if (now) now->destroy(now);
    now = NULL;
    if (surface) DestroyWindow(surface);
    surface = NULL;
}

void device_set_mode(RenderMode m)
{
    mode = m;
    memset(broken, 0, sizeof broken);   /* asking again deserves another try */
    decide();
}

void device_surroundings_changed(void) { decide(); }

double device_keep_awake(bool in_use)
{
    static double last;
    if (!in_use || !other || !now || active == MODE_CPU) return -1;
    double t = clock_now();
    if (t - last >= AWAKE) { last = t; d3d11_touch(now); }
    return AWAKE - (t - last);
}

void device_resize(int w, int h)
{
    width = imax(1, w);
    height = imax(1, h);
    SetWindowPos(surface, NULL, 0, 0, width, height, SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    if (!now->resize(now, width, height) && active != MODE_CPU) { broken[active] = true; decide(); }
}

void device_draw(const Frame *f)
{
    if (!now || now->draw(now, f) || active == MODE_CPU) return;
    /* the driver was updated or the card went away: keep going with the processor and try again */
    static double strikes;
    if (++strikes > 3) broken[active] = true;
    use_cpu();
    decide();
}

RenderMode device_mode(void) { return mode; }
RenderMode device_active(void) { return active; }
RenderWhy device_why(void) { return why; }
bool device_known(void) { return known; }
const Adapters *device_adapters(void) { return &cards; }

const char *device_name(void)
{
    const Adapter *a = active == MODE_CPU ? NULL : adapters_get(&cards, active == MODE_DEDICATED);
    return a ? a->name : "";
}

bool device_available(RenderMode m)
{
    return m == MODE_AUTO || m == MODE_CPU || adapters_get(&cards, m == MODE_DEDICATED) != NULL;
}

u64 device_memory(void) { return active == MODE_CPU || !now ? 0 : d3d11_memory(now); }
