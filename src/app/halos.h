/* The halos the user keeps, in halos.json. */
#ifndef IRO_APP_HALOS_H
#define IRO_APP_HALOS_H

#include "doc/effects.h"

int halos_count(void);
const char *halos_name(int i);
const Fx *halos_at(int i);
void halos_keep(const char *name, const Fx *f);         /* in the place of the one with that name, if there is */
void halos_forget(int i);

#endif
