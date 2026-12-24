#include "render/adapters.h"
#include "core/str.h"
#include <d3d11_3.h>
#include <dxgi1_6.h>

static bool same(LUID a, LUID b) { return a.LowPart == b.LowPart && a.HighPart == b.HighPart; }

/* With one card alone, ask it: an integrated one shares the memory of the processor. */
static bool shares_memory(IDXGIAdapter1 *a)
{
    ID3D11Device *dev = NULL;
    D3D11_FEATURE_DATA_D3D11_OPTIONS2 o = { 0 };
    if (FAILED(D3D11CreateDevice((IDXGIAdapter *)a, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &dev, NULL, NULL))) return true;
    ID3D11Device_CheckFeatureSupport(dev, D3D11_FEATURE_D3D11_OPTIONS2, &o, sizeof o);
    ID3D11Device_Release(dev);
    return o.UnifiedMemoryArchitecture;
}

static IDXGIAdapter1 *best(IDXGIFactory6 *f, DXGI_GPU_PREFERENCE want, DXGI_ADAPTER_DESC1 *d)
{
    IDXGIAdapter1 *a = NULL;
    for (UINT i = 0; SUCCEEDED(IDXGIFactory6_EnumAdapterByGpuPreference(f, i, want, &IID_IDXGIAdapter1, (void **)&a)); i++) {
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(a, d)) && !(d->Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) return a;
        IDXGIAdapter1_Release(a);
    }
    return NULL;
}

static void add(Adapters *out, const DXGI_ADAPTER_DESC1 *d, bool dedicated)
{
    Adapter *a = &out->v[out->n++];
    char *name = wide_to_utf8(d->Description);
    str_copy(a->name, sizeof a->name, name);
    mem_free(name);
    a->luid = d->AdapterLuid;
    a->memory = d->DedicatedVideoMemory;
    a->dedicated = dedicated;
}

void adapters_find(Adapters *out)
{
    out->n = 0;
    IDXGIFactory6 *f = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory6, (void **)&f))) return;
    DXGI_ADAPTER_DESC1 low, high;
    IDXGIAdapter1 *a = best(f, DXGI_GPU_PREFERENCE_MINIMUM_POWER, &low);
    IDXGIAdapter1 *b = best(f, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, &high);
    if (a && b) {
        if (same(low.AdapterLuid, high.AdapterLuid)) add(out, &low, !shares_memory(a));
        else {
            add(out, &high, true);
            add(out, &low, false);
        }
    }
    if (a) IDXGIAdapter1_Release(a);
    if (b) IDXGIAdapter1_Release(b);
    IDXGIFactory6_Release(f);
}

const Adapter *adapters_get(const Adapters *a, bool dedicated)
{
    for (int i = 0; i < a->n; i++) if (a->v[i].dedicated == dedicated) return &a->v[i];
    return NULL;
}

/* DXGI may say that the outputs belong to the card it is asked for, so Windows'
   own table of screens is read. */
bool adapters_of_window(HWND w, LUID *out)
{
    MONITORINFOEXW mi = { .cbSize = sizeof mi };
    UINT32 np = 0, nm = 0;
    bool found = false;
    if (!GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), (MONITORINFO *)&mi)) return false;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) || !np) return false;
    DISPLAYCONFIG_PATH_INFO *path = mem_alloc(np * sizeof *path);
    DISPLAYCONFIG_MODE_INFO *mode = mem_alloc((nm + 1) * sizeof *mode);
    if (!QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, path, &nm, mode, NULL))
        for (UINT32 i = 0; i < np && !found; i++) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME n = { 0 };
            n.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            n.header.size = sizeof n;
            n.header.adapterId = path[i].sourceInfo.adapterId;
            n.header.id = path[i].sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&n.header) || wcscmp(n.viewGdiDeviceName, mi.szDevice)) continue;
            *out = path[i].sourceInfo.adapterId;
            found = true;
        }
    mem_free(path);
    mem_free(mode);
    return found;
}