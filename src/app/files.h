/* The file of the project: opening it, saving it, and not losing it. */
#ifndef IRO_APP_FILES_H
#define IRO_APP_FILES_H

#include "doc/document.h"

/* Takes it; asks first about the one there was. folder: where it is saved at once
   under its name, or "" to leave that for later. */
void files_new(Project *p, const char *folder);
void files_open(const char *path);      /* NULL: asks which */
void files_save(bool other_name);
void files_close(void);
bool files_can_quit(void);              /* false: it is asking, and will close the window by itself */

bool files_changed(void);               /* there is something to save */
const char *files_path(void);           /* "" when it has none yet */
void files_folder(char *out, size_t cap);       /* where to propose putting something */
void files_project_came(void);          /* project_current() may be another one */

#endif
