/* The colours of the program. There are no lines between things, so what tells
   one surface from another is always one of these. */
#ifndef IRO_UI_THEME_H
#define IRO_UI_THEME_H

#include "core/base.h"

typedef struct {
    u32 window;         /* behind the panels, and the gaps between them */
    u32 surface;        /* a panel */
    u32 raised;         /* a control on a panel; a tab that is not in front */
    u32 hover, press;
    u32 text, muted;
    u32 accent, on_accent;
    u32 popup;          /* menus and dialogs */
    u32 pasteboard;     /* around the canvas */
    u32 checker_a, checker_b;
    u32 danger, shadow;
} Theme;

extern Theme theme;

/* Anything the file does not name keeps its colour from Iro Dark. */
bool theme_load(const char *json, size_t n);
u32 color_mix(u32 a, u32 b, float t);
u32 color_alpha(u32 c, float a);

#endif
