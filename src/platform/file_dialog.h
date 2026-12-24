/* Windows' own dialogs for choosing a file, on a thread of their own. */
#ifndef IRO_PLATFORM_FILE_DIALOG_H
#define IRO_PLATFORM_FILE_DIALOG_H

#include "core/base.h"

typedef struct { const char *name, *pattern; } FileKind;        /* "PNG", "*.png" */

typedef struct {
    bool save, folders;                 /* folders: one of them is chosen, not a file */
    void *owner;                        /* the window that waits */
    const char *title;
    FileKind kind[8];
    int kinds, chosen;
    const char *folder, *name;          /* may be NULL */
    const char *ext;                    /* added when none is written */
    void (*done)(const char *path, void *user);     /* on the interface thread; NULL: nothing was chosen */
    void *user;
} FileAsk;

/* Everything is copied. One at a time: false when there is one already. */
bool file_ask(const FileAsk *a);

#endif
