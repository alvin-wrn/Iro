/* The formulas of a project in its file. Ids are not the same the next time, so in the file
   formulas speak of the places of a list that says which thing each one is. */
#ifndef IRO_FILES_RULES_JSON_H
#define IRO_FILES_RULES_JSON_H

#include "core/json.h"
#include "doc/document.h"

void rules_write(JsonOut *w, const Project *p);         /* nothing when there are none */
/* Once everything else is there. Those that speak of something that is not are left out. */
void rules_read(const Json *j, Project *p);

#endif
