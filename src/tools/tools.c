#include "tools/tool.h"

static VEC(Tool *) all;
static char current[64] = "brush";

void tool_add(const Tool *t)
{
    Tool *n = mem_alloc(sizeof *n);
    *n = *t;
    vec_push(&all, n);
}

void tools_remove_owner(const void *owner)
{
    for (int i = all.n - 1; i >= 0; i--)
        if (all.v[i]->owner == owner) {
            mem_free(all.v[i]);
            vec_remove(&all, i);
        }
}

int tool_count(void) { return all.n; }
const Tool *tool_at(int i) { return all.v[i]; }

const Tool *tool_current(void)
{
    for (int i = 0; i < all.n; i++) if (!strcmp(all.v[i]->id, current)) return all.v[i];
    return all.v[0];            /* the extension it came from is gone */
}

void tool_choose(const char *id)
{
    snprintf(current, sizeof current, "%s", id);
    ui_dirty_all();
}

bool tool_key(int vk)
{
    for (int i = 0; i < all.n; i++) if (all.v[i]->key && all.v[i]->key == vk) { tool_choose(all.v[i]->id); return true; }
    return false;
}

void tools_register(void)
{
    tool_move_register();
    tool_brushes_register();
    tool_view_register();
}
