/* Extensions that are loaded. Interface thread only. */
#ifndef IRO_EXT_EXT_H
#define IRO_EXT_EXT_H

#include "core/base.h"
#include "iro.h"

/* Opening a DLL reads the disk, so it is done by a job; done() runs afterwards on
   the interface thread, with NULL if it went well or the reason if not. */
void ext_load(const char *id, const char *folder, const char *dll, void (*done)(const char *id, const char *error));
void ext_unload(const char *id);        /* waits for what it is painting */
void ext_unload_all(void);
bool ext_loaded(const char *id);
int ext_loading(void);                  /* how many are on their way */

extern const IroHost ext_host;          /* host.c */

#endif
