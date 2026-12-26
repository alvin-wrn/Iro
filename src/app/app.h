/* The program: what is on the window and when it runs. */
#ifndef IRO_APP_APP_H
#define IRO_APP_APP_H

#include "addons/addons.h"
#include "core/base.h"

int app_run(const char *data_folder, const char *project);     /* a file to open, or NULL */
/* Without a window: the project as a picture, with those values. 0 when it could be done. */
int app_export(const char *data, const char *project, const char *const *set, int n, const char *out);

/* Puts a language or theme to use and remembers it. */
void app_use(const Addon *a);
bool app_uses(const Addon *a);

void titlebar_layout(Rect r, bool setup);
#define TITLE_H 30.f
void statusbar_layout(Rect r);
#define STATUS_H 22.f
/* With no project open, instead of the workspace. */
void home_layout(Rect r);
void template_shape(Rect r, double w, double h, u32 color);     /* a page of those proportions, in the middle of r */
void welcome_layout(Rect r);            /* the workspace with nothing open */
void setup_layout(Rect r);              /* the first window */
void setup_start(void);
void setup_done(void);                  /* from setup.c: go to the workspace */
void commands_register(void);

/* A line on the status bar for a few seconds. */
void notice_say(const char *text, bool bad);

void project_dialog_new(void);
void project_dialog_from(const char *template_id);
void project_dialog_edit(void);
void canvas_dialog_add(void);
void canvas_dialog_size(void);
void export_dialog(bool picked);          /* picked: what is chosen in the list of layers, and not all */
void transform_dialog(void);

void monitor_sampled(void);             /* panels/monitor.c */

#endif
