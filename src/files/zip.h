/* ZIP archives (APPNOTE 6.3), up to 4 GB: what a self-contained project is. */
#ifndef IRO_FILES_ZIP_H
#define IRO_FILES_ZIP_H

#include "platform/fs.h"

typedef struct { char name[260]; bool deflated; u32 crc, size, packed, at; } ZipEntry;      /* at: of its local head */
typedef VEC(ZipEntry) ZipList;

/* ---- writing ---- */

typedef struct { FsOut *f; ZipList list; bool bad; } ZipOut;
/* A file whose bytes are written right after, as they are, with zip_add. */
void zip_begin(ZipOut *z, const char *name);
void zip_add(ZipOut *z, const void *data, size_t n);
void zip_end(ZipOut *z);
/* A file from the disk, compressed when that makes it smaller. */
bool zip_file(ZipOut *z, const char *name, const char *path);
/* An entry of another archive, as it is there. */
bool zip_copy(ZipOut *z, const char *name, const FsMap *from, const ZipEntry *e);
/* The table at the end. False when something went wrong or it is too big; then the
   file has to be closed with ok = false. */
bool zip_close(ZipOut *z);

/* ---- reading ---- */

bool zip_list(const FsMap *m, ZipList *out);    /* false: not one, or damaged */
const u8 *zip_data(const FsMap *m, const ZipEntry *e);          /* the bytes in the archive, or NULL */
bool zip_extract(const FsMap *m, const ZipEntry *e, const char *path);

#endif
