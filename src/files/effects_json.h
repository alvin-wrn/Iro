/* A list of effects, as projects and the user's own halos keep it. */
#ifndef IRO_FILES_EFFECTS_JSON_H
#define IRO_FILES_EFFECTS_JSON_H

#include "core/json.h"
#include "doc/effects.h"

void effects_write(JsonOut *w, const Effects *e);       /* under "effects"; what is as usual is not written */
Effects *effects_read(const Json *list);                /* NULL when there is none; those not known are left out */

#endif
