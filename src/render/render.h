/* What the interface asks to be drawn, and who draws it.

   A frame is a few lists of flat commands and the parts of the window that
   changed. Each backend must give the same picture. Colours are 0xAARRGGBB
   with the alpha not multiplied yet. */
#ifndef IRO_RENDER_RENDER_H
#define IRO_RENDER_RENDER_H

#include "core/base.h"

typedef enum {
    CMD_RECT,           /* rounded; four colours are blended between the corners */
    CMD_MASK,           /* a piece of the atlas at uv, tinted */
    CMD_IMAGE,          /* texture tex, uv from 0 to 1; a != 0: hard pixels */
    CMD_SHADOW,         /* around a box that is the rect minus a on each side */
    CMD_ARC,            /* radius = thickness, a = start, b = length; clockwise from the top */
    CMD_HUE_RING,       /* radius = thickness */
    CMD_CHECKER,        /* squares of a pixels, in the first two colours */
    CMD_LINE,           /* from uv.x0, uv.y0 to uv.x1, uv.y1; radius = thickness */
    /* a box of uv.x1 by uv.y1 whose corner is at uv.x0, uv.y0, turned: radius = cosine, b = sine; r is what it takes up */
    CMD_TURNED_IMAGE,   /* texture tex, from 0 to `part` of it; a != 0: hard pixels; color[0]: which sides are blended with what is behind: 1 left, 2 top, 4 right, 8 bottom;
                           color[1]: how many pixels of its neighbours it has around, only to blend with them; then it has a single level */
    CMD_TURNED_FILL,    /* color[0]; with a != 0, squares of a pixels in the first two colours */
    CMD_TURNED_SHADOW   /* around it, as far as a */
} CmdKind;

/* Uploaded to the graphics card as it is: 96 bytes, everything 4 bytes wide. */
typedef struct {
    Rect r, clip, uv;
    u32 color[4];       /* top left, top right, bottom left, bottom right */
    float radius, a, b;
    u32 kind;
    u32 tex, rev;       /* rev only makes a changed texture look like a changed command */
    float part[2];
} Cmd;

typedef struct { const Cmd *v; int n; } CmdList;
typedef struct { int x0, y0, x1, y1; } IRect;

#define MAX_DAMAGE 16
typedef struct { IRect v[MAX_DAMAGE]; int n; } Damage;
void damage_add(Damage *d, Rect r, int w, int h);

typedef struct { const CmdList *lists; int nlists; const Damage *damage; } Frame;

typedef struct Renderer Renderer;
struct Renderer {
    bool (*resize)(Renderer *, int w, int h);
    bool (*draw)(Renderer *, const Frame *);    /* false: the device is gone */
    void (*destroy)(Renderer *);
};

/* Textures live here, in main memory; each backend copies what it needs. */
typedef struct { u32 *px; int w, h, levels; u32 rev; bool used; } Texture;
u32 texture_new(void);                          /* never 0 */
void texture_free(u32 id);
/* Pixels are premultiplied BGRA, each level half the one before, one after another. */
void texture_set(u32 id, int w, int h, int levels, const u32 *px);
const Texture *texture_get(u32 id);
int texture_count(void);                        /* ids go up to this, included */
/* A graphics card keeps its own copy, so ours can go. What was dropped has to be
   set again by its owner when the epoch changes, which is when the backend does. */
void texture_drop_pixels(u32 id);
u32 texture_epoch(void);
void texture_new_epoch(void);

#endif
