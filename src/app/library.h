/* The projects that were open lately, and how lists are preferred. Kept in
   library.json; what each one looks like is read from its own file, on another
   thread and only for those in view. */
#ifndef IRO_APP_LIBRARY_H
#define IRO_APP_LIBRARY_H

#include "files/project_file.h"

typedef enum { LOOK_NOT, LOOK_ASKED, LOOK_READY, LOOK_MISSING } LookState;
typedef struct {
    char path[1024];
    i64 when;                   /* seconds since 1970 */
    LookState state;
    Peek peek;                  /* px is gone: it is in tex */
    u32 tex, rev, epoch;
} Recent;

typedef struct {
    bool projects_list, templates_list;         /* false: with big pictures */
    char folder[520];                           /* where new projects go; "" = asked when saving */
    bool per_cm;                                /* resolutions, in pixels per centimetre */
} LibraryPrefs;

extern LibraryPrefs library_prefs;

void library_load(void);
void library_save(void);
int library_count(void);
Recent *library_at(int i);                      /* the last one used is the first */
void library_look(Recent *r);                   /* asks for its picture, if it has not been */
void library_used(const char *path);            /* opened or saved now */
void library_forget(int i);                     /* the file stays */

#endif
