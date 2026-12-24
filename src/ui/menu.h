/* The pop-up menu. One at a time. */
#ifndef IRO_UI_MENU_H
#define IRO_UI_MENU_H

#include "ui/ui.h"

typedef struct {
    char label[96], icon[256], keys[32];
    char sub[32];               /* the menu that opens beside it, or "" */
    bool disabled, checked;
    int group;
    void (*run)(void *user);
    void *user;
} MenuItem;

void menu_open(const MenuItem *items, int n, Rect anchor);
/* Who knows what is in a menu of that name; returns how many. */
void menu_set_filler(int (*fill)(const char *name, MenuItem *out, int cap));
void menu_close(void);
bool menu_is_open(void);
void menu_layout(void);         /* adds its view, if it is open */
/* The part of the window that stays alive under an open menu: moving over
   another title of the menu bar changes the menu. */
void menu_set_passthrough(Rect r);

#endif
