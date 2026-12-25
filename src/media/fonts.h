/* The fonts there are: those of the device, and those that a project brings. */
#ifndef IRO_MEDIA_FONTS_H
#define IRO_MEDIA_FONTS_H

#include "gfx/font.h"
#include "jobs/jobs.h"

typedef struct {
    FontNames is;
    char *where;                /* as in resources.h */
    int face;
    bool brought;               /* it is not of the device */
} FontFace;
typedef VEC(FontFace) FontList;

/* Interface thread. It is read the first time it is asked for, and grows as files
   are read; `changed` is called each time. Families in order, and in each one from
   the lightest. */
void fonts_start(void (*changed)(void));
const FontList *fonts_now(void);
void fonts_bring(const char *where);            /* one more file, once */

/* Any thread but the interface: waits until they are all known. */
bool fonts_find(const char *family, const char *style, char *where, size_t cap, int *face);
void fonts_stop(void);

/* An open one, shared by whoever wants it and closed some time after nobody does. */
typedef struct Typeface Typeface;
Typeface *typeface_get(const char *where, int face);    /* not from the interface; NULL when it cannot be read */
/* From the interface: NULL while it is read, and then `ready` is called; *failed when it cannot. */
Typeface *typeface_ask(const char *where, int face, JobFn ready, bool *failed);
void typeface_free(Typeface *t);
const Font *typeface_font(const Typeface *t);

#endif
