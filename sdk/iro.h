/* The interface between Iro and its extensions. C99, nothing else needed.

   An extension is a DLL that exports one function:

       IRO_EXPORT int iro_extension(const IroHost *host, IroExtension *self);

   It is called once, on the interface thread. Keep both pointers: they are good
   until the extension is unloaded. Return 1 if all is well, or 0 to be unloaded.
   What was added (panels, commands, tools) is taken away by Iro when the
   extension goes; `closing`, if set, is called before that.

   Rules:
   - Everything is called on the interface thread, but filters and jobs, which
     run on several others and must not use the host, except for to_ui.
   - Nothing that takes time belongs in a callback: use job().
   - Text is UTF-8. Colours are 0xAARRGGBB. Measures are in units of 1/96 inch,
     whatever the screen, except where it says pixels.
   - Only fields at the end are ever added. Check `size` before using one that
     came after the version you were built for. */
#ifndef IRO_SDK_H
#define IRO_SDK_H

#include <stddef.h>
#include <stdint.h>

#define IRO_API 1

#ifdef __cplusplus
#define IRO_EXPORT extern "C" __declspec(dllexport)
#else
#define IRO_EXPORT __declspec(dllexport)
#endif

typedef struct IroExtension {
    const char *id;                     /* the name of its folder */
    const char *folder;                 /* where its files are, and where it may keep its own */
    void *user;                         /* yours */
    void (*closing)(struct IroExtension *self);
} IroExtension;

typedef struct { float x, y, w, h; } IroRect;

typedef enum { IRO_SIDE_CENTER, IRO_SIDE_LEFT, IRO_SIDE_RIGHT, IRO_SIDE_BOTTOM } IroSide;
typedef enum {
    IRO_COLOR_SURFACE, IRO_COLOR_RAISED, IRO_COLOR_HOVER, IRO_COLOR_TEXT, IRO_COLOR_MUTED,
    IRO_COLOR_ACCENT, IRO_COLOR_ON_ACCENT, IRO_COLOR_DANGER
} IroThemeColor;

/* A tab that can be docked anywhere. draw runs again whenever something in it
   may have changed; draw everything each time, Iro only paints the difference. */
typedef struct {
    const char *id, *title;
    const char *icon;                   /* the "d" of an SVG path in a box of 24 x 24, drawn as a line */
    IroSide side;                       /* where it opens the first time */
    float size;                         /* width, or height at the bottom */
    void (*draw)(IroRect area, void *user);
    void *user;
} IroPanel;

/* An entry in one or several menus: "file", "edit", "image", "layer", "view", "window", and the
   context menus "canvas", "color" and "tab", separated by spaces. */
typedef struct {
    const char *id, *label, *icon, *menus;
    int key;                            /* virtual key code with Ctrl, or 0 */
    void (*run)(void *user);
    int (*enabled)(void *user);         /* may be NULL */
    int (*checked)(void *user);         /* may be NULL */
    void *user;
} IroCommand;

typedef struct {
    float x, y;                         /* pixels of the picture */
    int shift, ctrl, alt;
} IroPointer;

typedef struct {
    const char *id, *name, *icon;
    void (*down)(IroPointer p, void *user);
    void (*move)(IroPointer p, void *user);     /* while the button is down */
    void (*up)(IroPointer p, void *user);
    /* Its properties, in the panel of that name. Returns the height used. */
    float (*options)(IroRect area, void *user);
    float (*size)(void *user);          /* pixels of the circle at the pointer; may be NULL */
    void *user;
} IroTool;

typedef struct {
    uint32_t color;
    float size, hardness, opacity, flow, spacing;       /* pixels; the rest from 0 to 1 */
    int erase;
} IroBrush;

/* Works on a piece of the picture: premultiplied BGRA, stride in pixels. */
typedef void (*IroFilter)(uint32_t *px, int stride, int x, int y, int w, int h, void *user);

typedef struct IroHost {
    uint32_t api, size;                 /* IRO_API, sizeof(IroHost) */
    const char *version;                /* of Iro */

    /* ---- adding things ---- */
    int (*add_panel)(IroExtension *self, const IroPanel *p);
    int (*add_command)(IroExtension *self, const IroCommand *c);
    int (*add_tool)(IroExtension *self, const IroTool *t);

    /* ---- the program ---- */
    const char *(*language)(void);      /* "es", "pt-BR" */
    uint32_t (*theme_color)(IroThemeColor which);
    void (*open_panel)(IroExtension *self, const char *id);
    void (*redraw)(void);               /* something of yours changed outside a callback */
    void (*log)(IroExtension *self, const char *text);
    /* work runs on another thread; done, later, on this one. done may be NULL. */
    void (*job)(void (*work)(void *user), void (*done)(void *user), void *user);
    void (*to_ui)(void (*fn)(void *user), void *user);  /* from any thread */

    /* ---- the picture ---- */
    int (*picture_size)(int *w, int *h);        /* 0 when there is none */
    uint32_t (*color)(void);
    void (*set_color)(uint32_t rgb);
    void (*stroke_begin)(const IroBrush *b);
    void (*stroke_to)(float x, float y);        /* a line of dabs */
    void (*stroke_dab)(float x, float y, float size, float alpha);
    void (*stroke_end)(void);                   /* one step of undo */
    void (*filter)(IroFilter fn, void *user);   /* the whole picture, in parallel, one step of undo */

    /* ---- drawing, inside draw() and options() ---- */
    void (*fill)(IroRect r, float radius, uint32_t color);
    void (*text)(IroRect r, int align, int strong, float size, uint32_t color, const char *s);  /* align: 0 left, 1 centre, 2 right */
    float (*text_width)(int strong, float size, const char *s);
    void (*icon)(IroRect r, const char *path, float size, uint32_t color);

    /* ---- controls: each tells what happened to it now. id must be different for
       each control of a panel. ---- */
    int (*button)(const char *id, IroRect r, const char *label, int primary);
    int (*toggle)(const char *id, IroRect r, const char *label, int *on);
    int (*slider)(const char *id, IroRect r, const char *label, double *v, double lo, double hi, const char *unit);     /* 22 high */
    int (*text_field)(const char *id, IroRect r, char *buf, size_t cap);
    /* An area of your own. Bits: 1 the mouse is over, 2 held, 4 clicked, 8 right click. */
    int (*area)(const char *id, IroRect r, const char *tip);
    void (*mouse)(float *x, float *y);

    /* Opens a context menu of Iro at the mouse, with all its entries. */
    void (*open_menu)(const char *menu);
} IroHost;

typedef int (*IroExtensionFn)(const IroHost *host, IroExtension *self);

#endif
