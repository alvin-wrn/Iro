/* Text of the clipboard. */
#ifndef IRO_PLATFORM_CLIPBOARD_H
#define IRO_PLATFORM_CLIPBOARD_H

char *clipboard_get(void);      /* free with mem_free; NULL if there is no text */
void clipboard_set(const char *s);

#endif
