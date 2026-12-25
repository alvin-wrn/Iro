/* The interface. Lives on one thread.

   The window is a stack of views. A view is a function that writes the commands
   of its rectangle and answers to the mouse while it does so. It runs again only
   when something it shows may have changed; then the new commands are compared
   with the old ones, and only the pixels under the difference are drawn. */
#ifndef IRO_UI_UI_H
#define IRO_UI_UI_H

#include "gfx/text.h"
#include "render/render.h"
#include "ui/theme.h"

enum { MOUSE_LEFT, MOUSE_RIGHT, MOUSE_MIDDLE };

typedef enum { CURSOR_ARROW, CURSOR_HAND, CURSOR_TEXT, CURSOR_WE, CURSOR_NS, CURSOR_CROSS, CURSOR_MOVE, CURSOR_NONE, CURSOR_NWSE, CURSOR_NESW } Cursor;

typedef struct {
    float x, y;
    bool inside;                    /* the mouse is over the window */
    bool down[3];
    bool pressed[3], released[3];   /* since the last time views ran */
    int clicks;                     /* 2 on a double click, 3 on a triple one */
    float wheel;                    /* notches, up is positive */
    bool shift, ctrl, alt;
    int keys[8], nkeys;             /* virtual key codes, with repeats */
    char text[64];                  /* typed characters */
    float pressure;                 /* of a pen, 0 to 1; with the mouse always 1 */
    bool eraser;                    /* the other end of the pen */
    struct { float x, y, pressure; } trail[128];    /* all the places it went through since the last time, the last one too */
    int ntrail;
} Input;

extern Input in;

/* ---- views ---- */

typedef void (*ViewFn)(Rect r, void *user);

void ui_init(void (*layout)(void), float scale);
void ui_set_scale(float scale);
void ui_set_size(int w, int h);
Rect ui_window(void);
/* From the layout function, in order from back to front. */
void ui_view(u32 id, Rect r, ViewFn fn, void *user);
void ui_view_shadow(float margin);  /* that much around the last one is only its shadow: the mouse goes through */
void ui_dirty(u32 id);
void ui_dirty_all(void);
void ui_redraw_all(void);           /* the pixels themselves were lost */
bool ui_pending(void);
u32 ui_view_now(void);              /* the one that is running */
u32 ui_run(void);                   /* how many have been run: another number each time */
/* Runs what is dirty; draws if something changed and draw is set. */
void ui_frame(bool draw);
/* Seconds until something has to happen by itself, or negative. */
double ui_next_event(void);
Cursor ui_cursor(void);
/* What the last frame cost, for the resource monitor. */
typedef struct { double build_ms, draw_ms; int commands; float area; u32 frames; } UiStats;
UiStats ui_stats(void);

/* Input, from the window. */
void ui_mouse_move(float x, float y);
void ui_mouse_trail(float x, float y, float pressure, bool eraser);      /* before moving to the last of them */
void ui_mouse_leave(void);
void ui_mouse_button(int button, bool down, int clicks);
void ui_mouse_wheel(float notches);
void ui_key(int vk);
void ui_char(u32 cp);
void ui_mods(bool shift, bool ctrl, bool alt);
void ui_cancel(void);               /* the mouse was taken away: let go of everything */

/* ---- measures ---- */

float dp(float v);                  /* to whole pixels */
float ui_scale(void);
#define TEXT_BODY 12.f
#define TEXT_SMALL 11.f
#define TEXT_TITLE 18.f

/* ---- drawing, inside a view ---- */

typedef enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT } Align;

void clip_push(Rect r);
void clip_pop(void);
Rect clip_now(void);
void draw_rect(Rect r, float radius, u32 color);
void draw_gradient(Rect r, float radius, u32 tl, u32 tr, u32 bl, u32 br);
void draw_shadow(Rect box, float radius, float blur);
void draw_arc(float cx, float cy, float radius, float thickness, float from, float length, u32 color);
void draw_hue_ring(float cx, float cy, float radius, float thickness);
void draw_checker(Rect r, float cell);
void draw_line(float x0, float y0, float x1, float y1, float thickness, u32 color);
void draw_image(Rect r, Rect uv, u32 tex, u32 rev, bool hard);
/* On one line, centred in height, cut with "…" when it does not fit. Returns its width. */
/* A box whose corner is at x, y and that is turned: c and s are the cosine and the sine. */
typedef struct { float x, y, w, h, c, s; } Turned;
enum { SOFT_LEFT = 1, SOFT_TOP = 2, SOFT_RIGHT = 4, SOFT_BOTTOM = 8 };
void draw_turned_image(Turned t, float u, float v, u32 tex, u32 rev, bool hard, int soft, int edge);     /* from 0 to u, v of it. soft: sides that are not next to another piece; edge: pixels of its neighbours around it */
void draw_turned_rect(Turned t, u32 color);
void draw_turned_checker(Turned t, float cell);
void draw_turned_shadow(Turned t, float blur);
float draw_text(Rect r, Align align, FontKind kind, float size, u32 color, const char *s);
/* A few letters of another font, up to the right side. */
void draw_sample(Rect r, const Font *f, u64 id, float size, u32 color, const char *s);
/* In several lines; returns the height. With draw = false it only measures. */
float draw_paragraph(Rect r, float size, u32 color, const char *s, bool draw);
/* An SVG of assets/icons, or the path data of an extension when it starts with "M". */
void draw_icon(Rect r, const char *icon, float size, u32 color);
float text_dp(FontKind kind, float size, const char *s);

/* ---- interaction, inside a view ---- */

u32 ui_id(const char *name, int n);     /* differs between views */
typedef struct { bool hot, held, pressed, clicked, twice, menu; } Act;
Act ui_act(u32 id, Rect r);
bool ui_over(Rect r);
void ui_set_cursor(Cursor c);
void ui_tip(u32 id, Rect r, const char *text);
u32 ui_active(void);
void ui_release(void);
void ui_grab(u32 id);                /* it keeps the mouse until every button is up, as with the left one */
u32 ui_focus(void);
void ui_set_focus(u32 id);
void ui_wake_after(double seconds);     /* run this view again then */
bool ui_key_hit(int vk);                /* takes the key */
u32 ui_gesture(void);                   /* the same from a press until the next one */
bool ui_typing(void);                   /* a text field has the keyboard */

#endif
