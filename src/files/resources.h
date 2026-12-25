/* Where the files that a project uses are, and their copies when it is saved.

   A path is that of a file, or "archive|name" for one inside a self-contained
   project. After saving, the copy is the one that counts: the project in memory
   keeps the first path, and here is written down where that one went. */
#ifndef IRO_FILES_RESOURCES_H
#define IRO_FILES_RESOURCES_H

#include "doc/document.h"
#include "files/zip.h"

/* From any thread. */
void resource_where(const Project *p, const Resource *r, char *out, size_t cap);
bool resource_exists(const Project *p, const Resource *r);
bool resource_extract(const char *where, const char *to);       /* a copy of it */

/* Its bytes, also of one inside an archive. */
typedef struct { const u8 *p; size_t n; FsMap map; u8 *own; } ResourceView;
bool resource_view(const char *where, ResourceView *v);
void resource_unview(ResourceView *v);

/* What a save did with each one; it counts once the project itself is written. */
typedef struct { u32 project; char from[520], to[520]; } Moved;
typedef VEC(Moved) MovedVec;
void resources_moved(MovedVec *v);      /* takes it */

/* Copies into the folder of the project those that are not there yet, never over
   another file. rel[i]: what to write down for each. Returns how many are missing. */
int resources_to_folder(const Project *p, const char *folder, char (*rel)[520], MovedVec *moved);
int resources_to_zip(const Project *p, ZipOut *z, const char *path, char (*rel)[520], MovedVec *moved);

#endif
