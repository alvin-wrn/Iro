/* What of a layer is open in the list of layers: itself, and in it the folders of its guides, of
   its effects, of its references and of what ties it. All of it is closed until it is opened, or until something
   in it is chosen; it is of the panel, and not of the project. Layer 0 is the background. */
#ifndef IRO_PANELS_FOLDS_H
#define IRO_PANELS_FOLDS_H

#include "doc/document.h"

typedef enum { FOLD_LAYER, FOLD_GUIDES, FOLD_EFFECTS, FOLD_REFS, FOLD_TIES, FOLDS = 8 } Fold;

bool fold_is_open(u32 layer, Fold f);           /* that one by itself: it may be in a layer that is closed */
void fold_set(u32 layer, Fold f, bool open);
/* Opens what has the guide or the effect that has just been chosen. */
void folds_follow(const Canvas *c);

#endif
