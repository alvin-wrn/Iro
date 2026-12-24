/* Everything that can be done from a menu or a key. Menus are not written
   anywhere: each one is made of the commands that say they belong to it, so an
   extension adds to any of them in the same way as Iro does. */
#ifndef IRO_APP_COMMANDS_H
#define IRO_APP_COMMANDS_H

#include "core/base.h"
#include "panels/panel.h"

/* Menus: "file", "edit", "image" (the canvas), "layer", "view", "window",
   "canvas" (right button on the canvas), "color" (on the colour panel), "tab" (on a tab). */
typedef struct {
    char id[64];
    char label[96];             /* a key of the language file, or the text itself */
    char icon[256];             /* a name in assets/icons, path data, or "" */
    char menu[32];              /* several, separated by spaces */
    int group;                  /* there is a gap between groups */
    int key;                    /* virtual key, or 0 */
    bool ctrl, shift;
    char sub[32];               /* the menu that opens beside it, instead of run */
    void (*run)(void *user);
    bool (*enabled)(void *user);    /* NULL: always */
    bool (*checked)(void *user);    /* NULL: never */
    void *user;
    const void *owner;          /* the extension, or NULL */
} Command;

void command_add(const Command *c);
void command_add_panel(const Panel *p);                /* its entry in the menu of windows */
void commands_remove_owner(const void *owner);
bool command_run(const char *id);
bool command_key(int vk, bool ctrl, bool shift);        /* true if one of them took it */

/* Opens a menu below a rectangle, or at a point when it is empty. */
void command_menu(const char *menu, Rect anchor);
const char *command_menu_open(void);                    /* which one is open, or "" */

#endif
