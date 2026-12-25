/* Sections of properties that several tools have. */
#ifndef IRO_TOOLS_SECTIONS_H
#define IRO_TOOLS_SECTIONS_H

#include "ui/values.h"

bool section_magnet(Rect *c);                   /* how what is moved is attracted; false: it is folded */
void section_follow(Rect *c);                   /* and what is painted, by the guides */
void section_help(Rect *c, const char *key);    /* how it is used; folded, it takes nothing */

#endif
