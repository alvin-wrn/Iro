/* The processor as a renderer: bands of the window drawn by the worker threads. */
#ifndef IRO_RENDER_CPU_H
#define IRO_RENDER_CPU_H

#include "platform/win.h"
#include "render/render.h"

Renderer *cpu_renderer_new(HWND surface);

/* Draws the lists inside one rectangle of a picture of 32 bits a pixel. */
void cpu_draw(u32 *px, int stride, IRect area, const CmdList *lists, int nlists);

#endif
