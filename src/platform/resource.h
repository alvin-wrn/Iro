/* Files that travel inside the program (see resources() in build.c). */
#ifndef IRO_PLATFORM_RESOURCE_H
#define IRO_PLATFORM_RESOURCE_H

#include <stddef.h>

const char *resource_get(const char *name, size_t *n);  /* NULL if there is none; not to be freed */

#endif
