/* A graphics card as a renderer. */
#ifndef IRO_RENDER_D3D11_H
#define IRO_RENDER_D3D11_H

#include "platform/win.h"
#include "render/render.h"

typedef struct GpuDevice GpuDevice;

/* Slow (tens to hundreds of milliseconds), so it is called from a job. */
GpuDevice *gpu_device_new(LUID adapter);
void gpu_device_free(GpuDevice *d);     /* only if it was never given to a renderer */

/* On the interface thread. Takes the device, also when it fails. other_card: the
   screen hangs from another one. */
Renderer *d3d11_renderer_new(GpuDevice *d, HWND surface, int w, int h, bool other_card);

/* A pixel of work, so that the card does not fall asleep. */
void d3d11_touch(Renderer *r);

/* Video memory in use by Iro, in bytes; 0 if unknown. */
u64 d3d11_memory(Renderer *r);

#endif
