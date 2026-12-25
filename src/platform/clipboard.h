/* The clipboard: text, pictures and files. */
#ifndef IRO_PLATFORM_CLIPBOARD_H
#define IRO_PLATFORM_CLIPBOARD_H

#include "core/base.h"

char *clipboard_get(void);      /* free with mem_free; NULL if there is no text */
void clipboard_set(const char *s);
void clipboard_private(void);   /* from now on the text stays inside: tests do not touch what others copied */

typedef enum { CLIP_NONE, CLIP_FILES, CLIP_PNG, CLIP_DIB } ClipKind;
/* What there is, the best way it is offered, and its bytes (mem_free). FILES: their
   paths, each one ended by a zero, and one more at the end. */
ClipKind clipboard_picture(unsigned char **data, size_t *n);
bool clipboard_has_picture(void);
/* w by h, premultiplied BGRA. */
void clipboard_set_picture(const u32 *px, int w, int h);

#endif
