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

/* The same as fs_write, piece by piece. Closing with ok = false, or after an error,
   leaves what there was before. */
typedef struct FsOut FsOut;
FsOut *fs_out_open(const char *path);           /* NULL when it cannot be written */
void fs_out_add(FsOut *f, const void *data, size_t n);
void fs_out_patch(FsOut *f, u64 at, const void *data, size_t n);    /* over what is already written */
u64 fs_out_at(const FsOut *f);
bool fs_out_close(FsOut *f, bool ok);

/* A file seen as memory; only what is looked at is read. */
typedef struct { const u8 *p; u64 n; } FsMap;
bool fs_map(const char *path, FsMap *m);
void fs_unmap(FsMap *m);

/* True for a relative path that cannot leave its folder. */
bool fs_path_is_safe(const char *rel);

#endif
