#include "core/idmap.h"

void idmap_make(IdMap *m, int most)
{
    u32 n = 16;
    while (n < (u32)most * 2) n *= 2;
    m->mask = n - 1;
    m->id = mem_alloc(n * sizeof *m->id);
    m->at = mem_alloc(n * sizeof *m->at);
}

static u32 place(const IdMap *m, u32 id)
{
    u32 k = id * 2654435761u >> 7 & m->mask;
    while (m->id[k] && m->id[k] != id) k = (k + 1) & m->mask;
    return k;
}

void idmap_put(IdMap *m, u32 id, int at)
{
    if (!id) return;
    u32 k = place(m, id);
    m->id[k] = id;
    m->at[k] = at;
}

int idmap_get(const IdMap *m, u32 id)
{
    if (!id) return -1;
    u32 k = place(m, id);
    return m->id[k] ? m->at[k] : -1;
}

void idmap_free(IdMap *m) { mem_free(m->id); mem_free(m->at); }
