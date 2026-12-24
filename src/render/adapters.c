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
