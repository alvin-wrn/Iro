/* A graphics card as a renderer. */
#ifndef IRO_RENDER_D3D11_H
#define IRO_RENDER_D3D11_H

#include "platform/win.h"
#include "render/render.h"

typedef struct GpuDevice GpuDevice;

/* Slow (tens to hundreds of milliseconds), so it is called from a job. */
GpuDevice *gpu_device_new(LUID adapter);
void gpu_device_free(GpuDevice *d);     /* only if it was never given to a renderer */

/* On the interface thread. Takes the device, also when it fails. */
Renderer *d3d11_renderer_new(GpuDevice *d, HWND surface, int w, int h);

/* Video memory in use by Iro, in bytes; 0 if unknown. */
u64 d3d11_memory(Renderer *r);

#endif
