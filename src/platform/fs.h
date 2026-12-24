/* Files and folders, with UTF-8 paths. */
#ifndef IRO_PLATFORM_FS_H
#define IRO_PLATFORM_FS_H

#include "core/str.h"

/* The result ends in an extra zero, not counted in *n. NULL when it cannot be read. */
char *fs_read(const char *path, size_t *n);
/* Written beside and then swapped, so that a power cut never leaves half a file. */
bool fs_write(const char *path, const void *data, size_t n);
bool fs_exists(const char *path);
bool fs_mkdirs(const char *path);
bool fs_remove(const char *path);
bool fs_remove_empty_dir(const char *path);

/* Names inside a folder, without "." and "..". */
typedef struct { char name[260]; bool dir; } FsEntry;
typedef VEC(FsEntry) FsList;
void fs_list(const char *path, FsList *out);

/* True for a relative path that cannot leave its folder. */
bool fs_path_is_safe(const char *rel);

#endif
