#include "render/d3d11/d3d11_backend.h"
#include "gfx/atlas.h"
#include "shaders.h"
#include <d3d11.h>
#include <dxgi1_4.h>

#define RELEASE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

struct GpuDevice {
    IDXGIAdapter1 *adapter;
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
};

typedef struct { ID3D11Texture2D *t; ID3D11ShaderResourceView *v; u32 rev; int w, h, levels; } GpuTexture;

typedef struct {
    Renderer base;
    GpuDevice d;
    HWND hwnd;
    IDXGISwapChain1 *chain;             /* NULL when the screen hangs from another card */
    ID3D11Texture2D *staging;           /* then the pixels go through here */
    ID3D11Texture2D *scene;             /* keeps the whole window between frames */
    ID3D11RenderTargetView *target;
    ID3D11Buffer *view, *cmds;
    ID3D11ShaderResourceView *cmds_v;
    int cmds_cap;
    ID3D11Texture2D *atlas;
    ID3D11ShaderResourceView *atlas_v;
    int atlas_h;
    ID3D11SamplerState *sampler[2];
    ID3D11BlendState *blend;
    ID3D11RasterizerState *raster;
    VEC(GpuTexture) tex;
    int w, h;
    Damage before;                      /* the other buffer still lacks this */
    bool first;
} Gpu;

GpuDevice *gpu_device_new(LUID luid)
{
    IDXGIFactory4 *factory = NULL;
    GpuDevice *d = mem_alloc(sizeof *d);
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&factory))) { mem_free(d); return NULL; }
    HRESULT hr = IDXGIFactory4_EnumAdapterByLuid(factory, luid, &IID_IDXGIAdapter1, (void **)&d->adapter);
    IDXGIFactory4_Release(factory);
    static const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0 };
    if (SUCCEEDED(hr))
        hr = D3D11CreateDevice((IDXGIAdapter *)d->adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                               levels, 1, D3D11_SDK_VERSION, &d->dev, NULL, &d->ctx);
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateVertexShader(d->dev, shader_vs, sizeof shader_vs, NULL, &d->vs);
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreatePixelShader(d->dev, shader_ps, sizeof shader_ps, NULL, &d->ps);
    if (FAILED(hr)) { gpu_device_free(d); return NULL; }
    /* one frame waiting at most: with more, what is seen falls behind the mouse */
    IDXGIDevice1 *x = NULL;
    if (SUCCEEDED(ID3D11Device_QueryInterface(d->dev, &IID_IDXGIDevice1, (void **)&x))) {
        IDXGIDevice1_SetMaximumFrameLatency(x, 1);
        IDXGIDevice1_Release(x);
    }
    return d;
}

static void device_release(GpuDevice *d)
{
    RELEASE(d->vs);
    RELEASE(d->ps);
    if (d->ctx) {
        ID3D11DeviceContext_ClearState(d->ctx);
        ID3D11DeviceContext_Flush(d->ctx);
    }
    RELEASE(d->ctx);
    RELEASE(d->dev);
    RELEASE(d->adapter);
}

void gpu_device_free(GpuDevice *d)
{
    if (!d) return;
    device_release(d);
    mem_free(d);
}

static void texture_release(GpuTexture *t)
{
    RELEASE(t->v);
    RELEASE(t->t);
    memset(t, 0, sizeof *t);
}

static bool make_scene(Gpu *g)
{
    RELEASE(g->target);
    RELEASE(g->scene);
    D3D11_TEXTURE2D_DESC td = { (UINT)g->w, (UINT)g->h, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0 };
    g->first = true;
    RELEASE(g->staging);
    if (!g->chain) {
        D3D11_TEXTURE2D_DESC sd = td;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.BindFlags = 0;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(ID3D11Device_CreateTexture2D(g->d.dev, &sd, NULL, &g->staging))) return false;
    }
    return SUCCEEDED(ID3D11Device_CreateTexture2D(g->d.dev, &td, NULL, &g->scene))
        && SUCCEEDED(ID3D11Device_CreateRenderTargetView(g->d.dev, (ID3D11Resource *)g->scene, NULL, &g->target));
}

static bool resize(Renderer *base, int w, int h)
{
    Gpu *g = (Gpu *)base;
    w = imax(1, w);
    h = imax(1, h);
    if (w == g->w && h == g->h) return true;
    g->w = w;
    g->h = h;
    ID3D11DeviceContext_OMSetRenderTargets(g->d.ctx, 0, NULL, NULL);
    if (g->chain && FAILED(IDXGISwapChain1_ResizeBuffers(g->chain, 0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0))) return false;
    return make_scene(g);
}

static bool sync_atlas(Gpu *g)
{
    int y0, y1, h = atlas_height();
    if (!h) return true;
    if (g->atlas_h != h) {
        RELEASE(g->atlas_v);
        RELEASE(g->atlas);
        D3D11_TEXTURE2D_DESC td = { (UINT)atlas_width(), (UINT)h, 1, 1, DXGI_FORMAT_R8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
        if (FAILED(ID3D11Device_CreateTexture2D(g->d.dev, &td, NULL, &g->atlas))
            || FAILED(ID3D11Device_CreateShaderResourceView(g->d.dev, (ID3D11Resource *)g->atlas, NULL, &g->atlas_v))) return false;
        g->atlas_h = h;
        atlas_mark_all_dirty();
    }
    if (atlas_take_dirty(&y0, &y1)) {
        D3D11_BOX b = { 0, (UINT)y0, 0, (UINT)atlas_width(), (UINT)y1, 1 };
        ID3D11DeviceContext_UpdateSubresource(g->d.ctx, (ID3D11Resource *)g->atlas, 0, &b, atlas_pixels() + (size_t)y0 * (size_t)atlas_width(), (UINT)atlas_width(), 0);
    }
    return true;
}

static bool sync_textures(Gpu *g)
{
    int n = texture_count();
    vec_reserve(&g->tex, n + 1);
    while (g->tex.n <= n) g->tex.v[g->tex.n++] = (GpuTexture){ 0 };
    for (int i = 1; i <= n; i++) {
        const Texture *t = texture_get((u32)i);
        GpuTexture *o = &g->tex.v[i];
        if (!t) { if (o->t) texture_release(o); continue; }
        if (!t->px || (o->t && o->rev == t->rev)) continue;
        if (!o->t || o->w != t->w || o->h != t->h || o->levels != t->levels) {
            texture_release(o);
            D3D11_TEXTURE2D_DESC td = { (UINT)t->w, (UINT)t->h, (UINT)t->levels, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
            if (FAILED(ID3D11Device_CreateTexture2D(g->d.dev, &td, NULL, &o->t))
                || FAILED(ID3D11Device_CreateShaderResourceView(g->d.dev, (ID3D11Resource *)o->t, NULL, &o->v))) return false;
            o->w = t->w;
            o->h = t->h;
            o->levels = t->levels;
        }
        const u32 *px = t->px;
        for (int l = 0; l < t->levels; l++) {
            int w = imax(1, t->w >> l), h = imax(1, t->h >> l);
            ID3D11DeviceContext_UpdateSubresource(g->d.ctx, (ID3D11Resource *)o->t, (UINT)l, NULL, px, (UINT)w * 4, 0);
            px += (size_t)w * (size_t)h;
        }
        o->rev = t->rev;
        texture_drop_pixels((u32)i);
    }
    return true;
}

static bool sync_cmds(Gpu *g, const Frame *f, int total)
{
    if (total > g->cmds_cap) {
        RELEASE(g->cmds_v);
        RELEASE(g->cmds);
        g->cmds_cap = imax(1024, total * 2);
        D3D11_BUFFER_DESC bd = { (UINT)g->cmds_cap * (UINT)sizeof(Cmd), D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(Cmd) };
        if (FAILED(ID3D11Device_CreateBuffer(g->d.dev, &bd, NULL, &g->cmds))
            || FAILED(ID3D11Device_CreateShaderResourceView(g->d.dev, (ID3D11Resource *)g->cmds, NULL, &g->cmds_v))) { g->cmds_cap = 0; return false; }
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ID3D11DeviceContext_Map(g->d.ctx, (ID3D11Resource *)g->cmds, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    Cmd *o = m.pData;
    for (int l = 0; l < f->nlists; l++) {
        if (f->lists[l].n) memcpy(o, f->lists[l].v, (size_t)f->lists[l].n * sizeof *o);
        o += f->lists[l].n;
    }
    ID3D11DeviceContext_Unmap(g->d.ctx, (ID3D11Resource *)g->cmds, 0);
    return true;
}

static void batch(Gpu *g, u32 tex, int first, int n)
{
    struct { float w, h; u32 first, pad; } v = { (float)g->w, (float)g->h, (u32)first, 0 };
    D3D11_MAPPED_SUBRESOURCE m;
    if (!n || FAILED(ID3D11DeviceContext_Map(g->d.ctx, (ID3D11Resource *)g->view, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    memcpy(m.pData, &v, sizeof v);
    ID3D11DeviceContext_Unmap(g->d.ctx, (ID3D11Resource *)g->view, 0);
    ID3D11ShaderResourceView *sv = tex && (int)tex < g->tex.n ? g->tex.v[tex].v : NULL;
    ID3D11DeviceContext_PSSetShaderResources(g->d.ctx, 2, 1, &sv);
    ID3D11DeviceContext_DrawInstanced(g->d.ctx, 4, (UINT)n, 0, 0);
}

/* Commands go in order; a batch ends only when the texture changes. */
static void draw_area(Gpu *g, const Frame *f, IRect r)
{
    D3D11_RECT sc = { r.x0, r.y0, r.x1, r.y1 };
    Rect area = { (float)r.x0, (float)r.y0, (float)r.x1, (float)r.y1 };
    ID3D11DeviceContext_RSSetScissorRects(g->d.ctx, 1, &sc);
    int at = 0, start = 0, n = 0;
    u32 tex = 0;
    for (int l = 0; l < f->nlists; l++)
        for (int i = 0; i < f->lists[l].n; i++, at++) {
            const Cmd *c = &f->lists[l].v[i];
            bool seen = !rect_empty(rect_and(area, rect_and(c->r, c->clip)));
            if (!seen) { batch(g, tex, start, n); n = 0; tex = 0; continue; }
            if (n && c->tex && tex && c->tex != tex) { batch(g, tex, start, n); n = 0; tex = 0; }
            if (!n) start = at;
            if (c->tex) tex = c->tex;
            n++;
        }
    batch(g, tex, start, n);
}

/* Handing frames to a screen of another card can take the driver seconds, or lose
   them until the next one. Only what changed is read back, and Windows puts it there. */
static bool carry(Gpu *g, const Damage *d)
{
    D3D11_MAPPED_SUBRESOURCE m;
    for (int i = 0; i < d->n; i++) {
        D3D11_BOX b = { (UINT)d->v[i].x0, (UINT)d->v[i].y0, 0, (UINT)d->v[i].x1, (UINT)d->v[i].y1, 1 };
        ID3D11DeviceContext_CopySubresourceRegion(g->d.ctx, (ID3D11Resource *)g->staging, 0, b.left, b.top, 0, (ID3D11Resource *)g->scene, 0, &b);
    }
    if (FAILED(ID3D11DeviceContext_Map(g->d.ctx, (ID3D11Resource *)g->staging, 0, D3D11_MAP_READ, 0, &m))) return false;
    HDC dc = GetDC(g->hwnd);
    for (int i = 0; i < d->n; i++) {
        IRect r = d->v[i];
        int w = r.x1 - r.x0, h = r.y1 - r.y0;
        BITMAPINFO bi = { .bmiHeader = { sizeof(BITMAPINFOHEADER), (LONG)(m.RowPitch / 4), -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
        SetDIBitsToDevice(dc, r.x0, r.y0, (DWORD)w, (DWORD)h, r.x0, 0, 0, (UINT)h, (const u8 *)m.pData + (size_t)r.y0 * m.RowPitch, &bi, DIB_RGB_COLORS);
    }
    ReleaseDC(g->hwnd, dc);
    ID3D11DeviceContext_Unmap(g->d.ctx, (ID3D11Resource *)g->staging, 0);
    return true;
}

static bool draw(Renderer *base, const Frame *f)
{
    Gpu *g = (Gpu *)base;
    ID3D11DeviceContext *ctx = g->d.ctx;
    int total = 0;
    for (int l = 0; l < f->nlists; l++) total += f->lists[l].n;
    if (!sync_atlas(g) || !sync_textures(g) || !sync_cmds(g, f, imax(1, total))) return false;

    D3D11_VIEWPORT vp = { 0, 0, (float)g->w, (float)g->h, 0, 1 };
    ID3D11ShaderResourceView *sv[2] = { g->cmds_v, g->atlas_v };
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &g->target, NULL);
    ID3D11DeviceContext_OMSetBlendState(ctx, g->blend, NULL, 0xFFFFFFFF);
    ID3D11DeviceContext_RSSetState(ctx, g->raster);
    ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
    ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_VSSetShader(ctx, g->d.vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(ctx, g->d.ps, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(ctx, 0, 1, &g->view);
    ID3D11DeviceContext_VSSetShaderResources(ctx, 0, 1, sv);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 2, sv);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 2, g->sampler);
    for (int i = 0; i < f->damage->n; i++) draw_area(g, f, f->damage->v[i]);

    if (!g->chain) { g->first = false; return carry(g, f->damage); }
    ID3D11Texture2D *back;
    if (FAILED(IDXGISwapChain1_GetBuffer(g->chain, 0, &IID_ID3D11Texture2D, (void **)&back))) return false;
    if (g->first) ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)back, (ID3D11Resource *)g->scene);
    else for (int k = 0; k < 2; k++) {
        const Damage *d = k ? f->damage : &g->before;
        for (int i = 0; i < d->n; i++) {
            IRect r = d->v[i];
            D3D11_BOX b = { (UINT)r.x0, (UINT)r.y0, 0, (UINT)r.x1, (UINT)r.y1, 1 };
            ID3D11DeviceContext_CopySubresourceRegion(ctx, (ID3D11Resource *)back, 0, b.left, b.top, 0, (ID3D11Resource *)g->scene, 0, &b);
        }
    }
    ID3D11Texture2D_Release(back);
    DXGI_PRESENT_PARAMETERS pp = { 0 };
    RECT dirty[MAX_DAMAGE];
    if (!g->first) {
        for (int i = 0; i < f->damage->n; i++) dirty[i] = (RECT){ f->damage->v[i].x0, f->damage->v[i].y0, f->damage->v[i].x1, f->damage->v[i].y1 };
        pp.DirtyRectsCount = (UINT)f->damage->n;
        pp.pDirtyRects = dirty;
    }
    g->before = *f->damage;
    if (g->first) { g->before.n = 1; g->before.v[0] = (IRect){ 0, 0, g->w, g->h }; g->first = false; }
    HRESULT hr = IDXGISwapChain1_Present1(g->chain, 0, 0, &pp);
    return SUCCEEDED(hr);
}

static void destroy(Renderer *base)
{
    Gpu *g = (Gpu *)base;
    for (int i = 0; i < g->tex.n; i++) texture_release(&g->tex.v[i]);
    vec_free(&g->tex);
    RELEASE(g->target);
    RELEASE(g->scene);
    RELEASE(g->staging);
    RELEASE(g->view);
    RELEASE(g->cmds_v);
    RELEASE(g->cmds);
    RELEASE(g->atlas_v);
    RELEASE(g->atlas);
    RELEASE(g->sampler[0]);
    RELEASE(g->sampler[1]);
    RELEASE(g->blend);
    RELEASE(g->raster);
    RELEASE(g->chain);
    device_release(&g->d);
    mem_free(g);
}

Renderer *d3d11_renderer_new(GpuDevice *d, HWND hwnd, int w, int h, bool other_card)
{
    Gpu *g = mem_alloc(sizeof *g);
    g->hwnd = hwnd;
    g->base = (Renderer){ resize, draw, destroy };
    g->d = *d;
    mem_free(d);
    g->w = imax(1, w);
    g->h = imax(1, h);
    IDXGIFactory2 *factory = NULL;
    HRESULT hr = other_card ? S_OK : IDXGIAdapter1_GetParent(g->d.adapter, &IID_IDXGIFactory2, (void **)&factory);
    if (factory) {
        DXGI_SWAP_CHAIN_DESC1 sd = { 0 };
        sd.Width = (UINT)g->w;
        sd.Height = (UINT)g->h;
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.Scaling = DXGI_SCALING_NONE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        hr = IDXGIFactory2_CreateSwapChainForHwnd(factory, (IUnknown *)g->d.dev, hwnd, &sd, NULL, NULL, &g->chain);
        IDXGIFactory2_MakeWindowAssociation(factory, hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
        IDXGIFactory2_Release(factory);
    }
    D3D11_BUFFER_DESC bd = { 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateBuffer(g->d.dev, &bd, NULL, &g->view);
    D3D11_SAMPLER_DESC ss = { 0 };
    ss.AddressU = ss.AddressV = ss.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    ss.MaxLOD = D3D11_FLOAT32_MAX;
    for (int i = 0; i < 2 && SUCCEEDED(hr); i++) {
        ss.Filter = i ? D3D11_FILTER_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        hr = ID3D11Device_CreateSamplerState(g->d.dev, &ss, &g->sampler[i]);
    }
    D3D11_BLEND_DESC bs = { 0 };
    bs.RenderTarget[0].BlendEnable = TRUE;
    bs.RenderTarget[0].SrcBlend = bs.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bs.RenderTarget[0].DestBlend = bs.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bs.RenderTarget[0].BlendOp = bs.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bs.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateBlendState(g->d.dev, &bs, &g->blend);
    D3D11_RASTERIZER_DESC rs = { 0 };
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.ScissorEnable = TRUE;
    rs.DepthClipEnable = TRUE;
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateRasterizerState(g->d.dev, &rs, &g->raster);
    if (FAILED(hr) || !make_scene(g)) { destroy(&g->base); return NULL; }
    return &g->base;
}

void d3d11_touch(Renderer *r)
{
    Gpu *g = (Gpu *)r;
    /* the smallest work that is not left out: the texture of the letters, one pixel */
    if (!g->atlas) return;
    D3D11_BOX b = { 0, 0, 0, 1, 1, 1 };
    ID3D11DeviceContext_UpdateSubresource(g->d.ctx, (ID3D11Resource *)g->atlas, 0, &b, atlas_pixels(), (UINT)atlas_width(), 0);
    ID3D11DeviceContext_Flush(g->d.ctx);
}

u64 d3d11_memory(Renderer *r)
{
    Gpu *g = (Gpu *)r;
    IDXGIAdapter3 *a = NULL;
    DXGI_QUERY_VIDEO_MEMORY_INFO local = { 0 }, shared = { 0 };
    if (FAILED(IDXGIAdapter1_QueryInterface(g->d.adapter, &IID_IDXGIAdapter3, (void **)&a))) return 0;
    IDXGIAdapter3_QueryVideoMemoryInfo(a, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local);
    IDXGIAdapter3_QueryVideoMemoryInfo(a, 0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &shared);
    IDXGIAdapter3_Release(a);
    return local.CurrentUsage + shared.CurrentUsage;
}
