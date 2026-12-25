/* Keeps what is seen of a layer up to date with its pixels and its effects. For the
   paint thread, and for whoever has a project that nobody else has yet. */
#ifndef IRO_DOC_DRESS_H
#define IRO_DOC_DRESS_H

#include "doc/document.h"

void layer_dress(const Canvas *c, Layer *l);            /* makes it if it is missing */
void canvas_dress(Canvas *c);                           /* that of all that are seen */
/* The pixels of the layer changed in that box: brings up to date the place where that
   is seen, which goes to `seen`. box: NULL, all of them. */
void layer_dress_again(const Canvas *c, const Layer *l, const int box[4], int seen[4]);

#endif
