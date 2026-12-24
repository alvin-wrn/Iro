/* Downloading over HTTPS. Blocks: only from jobs_run_blocking. */
#ifndef IRO_PLATFORM_HTTP_H
#define IRO_PLATFORM_HTTP_H

#include <stddef.h>

/* The whole answer, or NULL if it is not a 200 or passes `most` bytes. Ends in an
   extra zero, not counted. Free with mem_free. */
char *http_get(const char *url, size_t most, size_t *n);
void http_cancel_all(void);     /* the program is closing */

#endif
