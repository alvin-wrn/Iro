#include "jobs/jobs.h"
#include "render/cpu/cpu.h"

#define BAND 48                 /* rows a thread takes at a time */
#define ALONE (96 * 1024)       /* fewer pixels than this are not worth waking anybody */

typedef struct {
    Renderer base;
    HWND hwnd;
    HDC dc;
    HBITMAP bmp;
    HGDIOBJ old;
    u32 *px;
    int w, h, cap_w, cap_h;
} Cpu;

typedef struct { const Cpu *c; const Frame *f; IRect r; } Bands;

static void band(int i, void *ctx)
{
    const Bands *b = ctx;
    IRect r = b->r;
    r.y0 += i * BAND;
    r.y1 = imin(r.y1, r.y0 + BAND);
    cpu_draw(b->c->px, b->c->cap_w, r, b->f->lists, b->f->nlists);
}

static bool resize(Renderer *base, int w, int h)
{
    Cpu *c = (Cpu *)base;
    c->w = w;
    c->h = h;
    if (w <= c->cap_w && h <= c->cap_h && c->px) return true;
    /* some room to spare, so that dragging an edge does not allocate every time */
    int cw = (w + 255) & ~255, ch = (h + 255) & ~255;
    BITMAPINFO bi = { .bmiHeader = { sizeof(BITMAPINFOHEADER), cw, -ch, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
    void *px;
    HBITMAP bmp = CreateDIBSection(c->dc, &bi, DIB_RGB_COLORS, &px, NULL, 0);
    if (!bmp) return false;
    HGDIOBJ prev = SelectObject(c->dc, bmp);
    if (c->bmp) DeleteObject(c->bmp); else c->old = prev;
    c->bmp = bmp;
    c->px = px;
    c->cap_w = cw;
    c->cap_h = ch;
    return true;
}

static bool draw(Renderer *base, const Frame *f)
{
    Cpu *c = (Cpu *)base;
    if (!c->px) return false;
    GdiFlush();
    for (int i = 0; i < f->damage->n; i++) {
        IRect r = f->damage->v[i];
        int h = r.y1 - r.y0;
        Bands b = { c, f, r };
        if ((i64)(r.x1 - r.x0) * h < ALONE) cpu_draw(c->px, c->cap_w, r, f->lists, f->nlists);
        else jobs_for((h + BAND - 1) / BAND, band, &b);
    }
    HDC to = GetDC(c->hwnd);
    for (int i = 0; i < f->damage->n; i++) {
        IRect r = f->damage->v[i];
        BitBlt(to, r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0, c->dc, r.x0, r.y0, SRCCOPY);
    }
    ReleaseDC(c->hwnd, to);
    return true;
}

static void destroy(Renderer *base)
{
    Cpu *c = (Cpu *)base;
    if (c->bmp) {
        SelectObject(c->dc, c->old);
        DeleteObject(c->bmp);
    }
    DeleteDC(c->dc);
    mem_free(c);
}

Renderer *cpu_renderer_new(HWND hwnd)
{
    Cpu *c = mem_alloc(sizeof *c);
    c->base = (Renderer){ resize, draw, destroy };
    c->hwnd = hwnd;
    c->dc = CreateCompatibleDC(NULL);
    return &c->base;
}
