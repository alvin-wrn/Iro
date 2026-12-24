/* What is remembered between one time and the next. */
#ifndef IRO_APP_CONFIG_H
#define IRO_APP_CONFIG_H

#include "render/device.h"
#include "window/window.h"

typedef struct {
    bool ready;                 /* the first window has been answered */
    char language[48], theme[48];
    RenderMode render;
    Placement window;
} Config;

extern Config config;

/* folder: where everything of the user is kept, or NULL for %APPDATA%\Iro. */
void config_load(const char *folder);
void config_apply_layout(void);         /* gives the workspace the arrangement that was read */
void config_save(void);                 /* now, on this thread: it is a few kilobytes */
void config_file(const char *name, char *out, size_t cap);      /* one of those of the user */
const char *config_addons(void);        /* where add-ons are installed */

bool config_is_disabled(const char *extension);
void config_set_disabled(const char *extension, bool disabled);

#endif
