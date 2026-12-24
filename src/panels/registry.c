#include "panels/panel.h"

static VEC(Panel *) all;        /* pointers: they stay put while others come and go */

void panel_add(const Panel *p)
{
    if (panel_find(p->id)) return;
    Panel *n = mem_alloc(sizeof *n);
    *n = *p;
    vec_push(&all, n);
}

void panels_remove_owner(const void *owner)
{
    for (int i = all.n - 1; i >= 0; i--)
        if (all.v[i]->owner == owner) {
            mem_free(all.v[i]);
            vec_remove(&all, i);
        }
}

const Panel *panel_find(const char *id)
{
    for (int i = 0; i < all.n; i++) if (!strcmp(all.v[i]->id, id)) return all.v[i];
    return NULL;
}

int panel_count(void) { return all.n; }
const Panel *panel_at(int i) { return all.v[i]; }
