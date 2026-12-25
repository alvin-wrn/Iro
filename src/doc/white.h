/* What has to be white, or grey, in a picture: from it comes the balance of its colours. */
#ifndef IRO_DOC_WHITE_H
#define IRO_DOC_WHITE_H

#include "doc/document.h"

/* The effects of the layer with that balance in the first one of colour. around: how
   many pixels at each side of the place are looked at; 0: it is guessed from all of them. */
Effects *white_effects(const Canvas *c, const Layer *l, int x, int y, int around);

#endif
