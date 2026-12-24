/* The program: what is on the window and when it runs. */
#ifndef IRO_APP_APP_H
#define IRO_APP_APP_H

#include "addons/addons.h"
#include "core/base.h"

int app_run(const char *data_folder);

/* Puts a language or theme to use and remembers it. */
void app_use(const Addon *a);
bool app_uses(const Addon *a);

void titlebar_layout(Rect r, bool setup);
#define TITLE_H 38.f
void statusbar_layout(Rect r);
#define STATUS_H 26.f
void welcome_layout(Rect r);            /* the workspace with nothing open */
void setup_layout(Rect r);              /* the first window */
void setup_start(void);
void setup_done(void);                  /* from setup.c: go to the workspace */
void commands_register(void);

void new_dialog_open(void);
bool new_dialog_is_open(void);
void new_dialog_layout(void);

void monitor_sampled(void);             /* panels/monitor.c */

#endif
