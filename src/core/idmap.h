/* From an id, that is not 0, to where it is in some array. */
#ifndef IRO_CORE_IDMAP_H
#define IRO_CORE_IDMAP_H

#include "core/base.h"

typedef struct { u32 *id; int *at; u32 mask; } IdMap;

void idmap_make(IdMap *m, int most);            /* for that many, and no more */
void idmap_put(IdMap *m, u32 id, int at);       /* again: the last one counts */
int idmap_get(const IdMap *m, u32 id);          /* -1 when it is not there */
void idmap_free(IdMap *m);

#endif
