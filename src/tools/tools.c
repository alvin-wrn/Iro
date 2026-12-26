#include "tools/tool.h"

const char *const tool_families[TOOL_FAMILIES] = { "tools.image", "tools.vectors", "tools.choose", "tools.guides", "tools.view" };

static VEC(Tool *) all;
static char current[64] = "brush";

static int rank(const Tool *t)
{
    static const int at[TOOL_FAMILIES] = { [TOOLS_GUIDES] = 0, [TOOLS_CHOOSE] = 1, [TOOLS_IMAGE] = 2, [TOOLS_VECTORS] = 3, [TOOLS_VIEW] = 4 };
    return at[t->family];
}

void tool_add(const Tool *t)
{
    Tool *n = mem_alloc(sizeof *n);
    *n = *t;
    int at = all.n;
    while (at && rank(all.v[at - 1]) > rank(n)) at--;
    vec_insert(&all, at, n);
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
    for (int i = 0; i < all.n; i++) if (!strcmp(all.v[i]->id, "move")) return all.v[i];
    return all.v[0];            /* the extension it came from is gone */
}

void tool_rest(void)
{
    const Tool *t = all.n ? tool_current() : NULL;
    if (t && t->leave) t->leave(t->user);
}

void tool_choose(const char *id)
{
    if (strcmp(current, id)) tool_rest();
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
    tool_select_register();
    tool_brushes_register();
    tool_text_register();
    tool_node_register();
    tool_pen_register();
    tool_shape_register();
    tool_guide_register();
    tool_relate_register();
    tool_white_register();
    tool_view_register();
}
