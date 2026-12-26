/* How a layer was painted, as bytes for a file. docs/project-format.md says what each one is. */
#ifndef IRO_FILES_INK_FILE_H
#define IRO_FILES_INK_FILE_H

#include "core/str.h"
#include "doc/ink.h"

/* now: the pixels of the layer, that are in the file too: what is the same is not said twice. */
void ink_pack(const InkLog *k, const Store *now, StrBuf *out);
InkLog *ink_unpack(const u8 *p, size_t n, const Store *now);        /* NULL when it is broken */

#endif
