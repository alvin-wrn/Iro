/* Projects on the disk (.iro, .irop). docs/project-format.md says what is inside. */
#ifndef IRO_FILES_PROJECT_FILE_H
#define IRO_FILES_PROJECT_FILE_H

#include "doc/document.h"

/* Both from any thread but the interface; the project has to be a frozen one.
   missing: how many of its resources were not found; the rest is saved all the same. */
bool project_save(const Project *p, const char *path, int *missing);
/* NULL when it cannot be read; then *why is a key of the texts. */
Project *project_load(const char *path, const char **why);

/* What a list of projects shows, without opening it. */
#define PREVIEW 320                     /* its longer side, in pixels */
typedef struct { char name[96]; int w, h, canvases, pw, ph; ColorMode mode; double aspect; u32 *px; } Peek;     /* px: NULL in old ones */
bool project_peek(const char *path, Peek *out);         /* mem_free(px) */

const char *project_ext(Media m);       /* "iro", "irop" */

#endif
