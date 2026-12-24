/* The texts of the program in the language that was chosen. */
#ifndef IRO_I18N_LANG_H
#define IRO_I18N_LANG_H

#include "core/base.h"

/* What a language does not translate is shown in English; what English lacks, as
   the key itself, which is also how a text of an extension passes through. */
const char *tr(const char *key);

/* A file of flat "key": "text" pairs. */
bool lang_load(const char *code, const char *json, size_t n);
const char *lang_code(void);
/* "es" when Windows is in Spanish, and otherwise "en": the two that are built in. */
const char *lang_of_system(void);

#endif
