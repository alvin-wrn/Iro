/* Between loader.c and host.c only. */
#ifndef IRO_EXT_INTERNAL_H
#define IRO_EXT_INTERNAL_H

#include "iro.h"

void ext_wait_jobs(void);               /* until no code of an extension runs on another thread */

#endif
