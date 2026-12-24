/* Projects on the disk (.iro). docs/project-format.md says what is inside. */
#ifndef IRO_FILES_PROJECT_FILE_H
#define IRO_FILES_PROJECT_FILE_H

#include "doc/document.h"

/* From any thread but the interface; the project has to be a frozen one. */
bool project_save(const Project *p, const char *path);
/* NULL when it cannot be read; then *why is a key of the texts. */
Project *project_load(const char *path, const char **why);

#endif
