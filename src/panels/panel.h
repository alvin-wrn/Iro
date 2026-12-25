/* The kinds of window that can be docked. Those of Iro and those of extensions
   are registered in the same way. */
#ifndef IRO_PANELS_PANEL_H
#define IRO_PANELS_PANEL_H

#include "core/base.h"

/* Where it goes the first time it is opened. BESIDE: a column of its own at the left of the canvas. */
typedef enum { HOME_CENTER, HOME_LEFT, HOME_RIGHT, HOME_BOTTOM, HOME_BESIDE } PanelHome;

typedef struct {
    char id[64];
    char title[64];             /* a key of the language file, or the text itself */
    char icon[256];
    PanelHome home;
    bool bar;                   /* a strip of buttons: size is how thick it is at any side */
    bool plain;                 /* seen at once for what it is: alone in its group it takes no row for its name */
    float size;                 /* width at the sides, height at the bottom, in dp */
    float (*wants)(void);       /* the width that shows all of it in one row, in pixels; may be NULL */
    void (*draw)(Rect r, void *user);
    void (*visible)(bool on);   /* it came into view or went out of it; may be NULL */
    bool works;                 /* on a project: without one it is not shown */
    void *user;
    const void *owner;
} Panel;

void panel_add(const Panel *p);
void panels_remove_owner(const void *owner);
const Panel *panel_find(const char *id);
int panel_count(void);
const Panel *panel_at(int i);

/* Each of these registers itself; main calls them once. */
void panel_canvas_register(void);
void panel_canvases_register(void);
void panel_layers_register(void);
void panel_guides_register(void);

void panel_letters_register(void);
void panel_analysis_register(void);
void panel_resources_register(void);
void panel_color_register(void);
void panel_tool_options_register(void);
void panel_tools_register(void);
void panel_monitor_register(void);
void panel_console_register(void);
void panel_console_opened(void);        /* by somebody, and not with the rest of the window */
void panel_formulas_register(void);
void panel_settings_register(void);
void panel_addons_register(void);

#endif
