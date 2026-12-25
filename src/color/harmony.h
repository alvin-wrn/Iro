/* Colours that go well with one: those at certain angles of the wheel of hues, and
   the lighter and darker ones of each. */
#ifndef IRO_COLOR_HARMONY_H
#define IRO_COLOR_HARMONY_H

#include "core/base.h"

typedef enum { HARMONY_COMPLEMENT, HARMONY_SPLIT, HARMONY_TRIAD, HARMONY_SQUARE, HARMONY_TETRAD, HARMONY_ANALOGOUS, HARMONY_ONE, HARMONIES } Harmony;
extern const char *const harmony_ids[HARMONIES];

#define HARMONY_MOST 5
#define HARMONY_TONES 5         /* the one in the middle is the colour itself */

/* How far from the hue of the colour each one is, in turns; that of the colour is always one of them.
   HARMONY_ONE: all have the same hue, and change in saturation. Returns how many. */
int harmony_turns(Harmony h, float turn[HARMONY_MOST]);
/* 0xFFRRGGBB. column: which of them; tone: from 0, the lightest, to HARMONY_TONES - 1. The colour comes as 0xRRGGBB
   and its hue apart, as greys have none. */
u32 harmony_color(Harmony h, u32 rgb, float hue, int column, int tone);
bool harmony_is_own(Harmony h, int column);     /* the column of the colour itself */

#endif
