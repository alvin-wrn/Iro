#include "app/commands.h"
#include "core/str.h"
#include "i18n/lang.h"
#include "platform/win.h"
#include "ui/menu.h"

static VEC(Command) all;
static char open_menu[32];

void command_add(const Command *c) { vec_push(&all, *c); }

void commands_remove_owner(const void *owner)
{
    for (int i = all.n - 1; i >= 0; i--) if (all.v[i].owner == owner) vec_remove(&all, i);
}

static bool run(const Command *c)
{
    if (!c->run) return false;
    if (c->enabled && !c->enabled(c->user)) return false;
    Command copy = *c;          /* running it may change the list */
    copy.run(copy.user);
    ui_dirty_all();
    return true;
}

bool command_run(const char *id)
{
    for (int i = 0; i < all.n; i++) if (!strcmp(all.v[i].id, id)) return run(&all.v[i]);
    return false;
}

bool command_key(int vk, bool ctrl, bool shift)
{
    for (int i = 0; i < all.n; i++) {
        const Command *c = &all.v[i];
        if (c->key && c->key == vk && c->ctrl == ctrl && c->shift == shift) return run(c);
    }
    return false;
}

static bool belongs(const char *menus, const char *menu)
{
    size_t n = strlen(menu);
    for (const char *p = menus; (p = strstr(p, menu)) != NULL; p += n)
        if ((p == menus || p[-1] == ' ') && (!p[n] || p[n] == ' ')) return true;
    return false;
}

static void key_name(const Command *c, char *out, size_t cap)
{
    char k[16];
    if (!c->key) { *out = 0; return; }
    if (c->key >= VK_F1 && c->key <= VK_F12) snprintf(k, sizeof k, "F%d", c->key - VK_F1 + 1);
    else if (c->key == VK_OEM_PLUS) str_copy(k, sizeof k, "+");
    else if (c->key == VK_OEM_MINUS) str_copy(k, sizeof k, "-");
    else if (c->key == VK_OEM_COMMA) str_copy(k, sizeof k, ",");
    else if (c->key == VK_DELETE) str_copy(k, sizeof k, "Del");
    else snprintf(k, sizeof k, "%c", c->key);
    snprintf(out, cap, "%s%s%s", c->ctrl ? "Ctrl+" : "", c->shift ? "Shift+" : "", k);
}

static void picked(void *user)
{
    command_run(user);
}

/* The ids of the first level and of the one beside it live at the same time. */
static int fill(const char *menu, MenuItem *items, int cap, char (*ids)[64])
{
    int n = 0;
    for (int g = 0; g < 16; g++)
        for (int i = 0; i < all.n && n < cap; i++) {
            const Command *c = &all.v[i];
            if (iclamp(c->group, 0, 15) != g || !belongs(c->menu, menu)) continue;
            MenuItem *m = &items[n];
            memset(m, 0, sizeof *m);
            str_copy(ids[n], sizeof ids[n], c->id);
            str_copy(m->sub, sizeof m->sub, c->sub);
            str_copy(m->label, sizeof m->label, tr(c->label));
            str_copy(m->icon, sizeof m->icon, c->icon);
            key_name(c, m->keys, sizeof m->keys);
            m->disabled = c->enabled && !c->enabled(c->user);
            m->checked = c->checked && c->checked(c->user);
            m->group = g;
            m->run = picked;
            m->user = ids[n];
            n++;
        }
    return n;
}

static int fill_sub(const char *menu, MenuItem *items, int cap)
{
    static char ids[64][64];
    return fill(menu, items, imin(cap, 64), ids);
}

void command_menu(const char *menu, Rect anchor)
{
    static char ids[64][64];
    static MenuItem items[64];
    int n = fill(menu, items, 64, ids);
    menu_set_filler(fill_sub);
    str_copy(open_menu, sizeof open_menu, menu);
    menu_open(items, n, anchor);
}

const char *command_menu_open(void) { return menu_is_open() ? open_menu : ""; }
