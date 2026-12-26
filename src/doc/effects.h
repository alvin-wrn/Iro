/* What is done to a layer each time it is shown, without touching its pixels: they
   go one after another, each one over what the one before left. Nobody changes a
   list that is in a layer; another one takes its place. */
#ifndef IRO_DOC_EFFECTS_H
#define IRO_DOC_EFFECTS_H

#include "core/base.h"

typedef enum { FX_BLUR, FX_HALO, FX_COLOR, FX_LEVELS, FX_FILL, FX_KINDS } FxKind;
enum { BLUR_RADIUS };
/* How far it goes to each side; where it falls; how it joins with what is under the layer
   (a Blend); its symmetry; over the edge from inside; and whether each piece of the layer
   that touches no other has its own. Then what the light that goes around the shape does, in
   percentages: how much brighter it is behind what is thin or ends in a point, how much darker
   in the hollows, and how big the light is. The rest is in its points. */
enum { HALO_RIGHT, HALO_UP, HALO_LEFT, HALO_DOWN, HALO_X, HALO_Y, HALO_BLEND, HALO_SYMMETRY, HALO_INSIDE, HALO_ISLANDS, HALO_TIPS, HALO_HOLLOWS, HALO_LIGHT };
enum { COLOR_WARMTH, COLOR_TINT, COLOR_EXPOSURE, COLOR_CONTRAST, COLOR_SATURATION };
/* what was black, middle (its gamma) and white, and what black and white become; of 255 */
enum { LEVELS_BLACK, LEVELS_MIDDLE, LEVELS_WHITE, LEVELS_DARKEST, LEVELS_LIGHTEST };
/* a colour over those of the layer, without going out of it: fill.h. Its stops are in its points, with x from 0 to 1 and in order. */
enum { FILL_SHAPE, FILL_FRAME, FILL_BLEND, FILL_OPACITY, FILL_ANGLE, FILL_SCALE, FILL_X, FILL_Y };
#define FX_VALUES 13
#define FX_MOST 16                      /* in a layer */

/* The plane of a halo: its middle is the edge of the layer, and at 1 it is as far as it
   goes to that side. y goes up. */
typedef struct { float x, y; u32 color, mix; } HaloPoint;       /* 0xAARRGGBB, not premultiplied; mix, 1: only its opacity is its own, and halo_mix says the rest */
#define HALO_POINTS 32
/* All: a point is a ring. Both: what is at the right and above is also at the other sides.
   Those that repeat others are not in the list. */
typedef enum { EVEN_ALL, EVEN_BOTH, EVEN_SIDES, EVEN_UPDOWN, EVEN_NONE, EVEN_COUNT } Even;
extern const char *const even_ids[EVEN_COUNT];                  /* in files; also "halo.even.<id>" in the texts */

/* What each value is, for files, for the panel and to keep it in its place. */
typedef struct { const char *id; float lo, hi, usual, curve; const char *unit; } FxValue;      /* lo == hi: a yes or no */
typedef struct { const char *id; int values; FxValue value[FX_VALUES]; } FxInfo;
extern const FxInfo fx_info[FX_KINDS];  /* the texts are "fx.<id>" and "fx.<id>.<value>" */

typedef struct { FxKind kind; bool off; float v[FX_VALUES]; int points; HaloPoint point[HALO_POINTS]; u32 id; } Fx;         /* id: 0 until it is in a project */
typedef struct { volatile long refs; int n; Fx v[FX_MOST]; } Effects;

const char *const *fx_words(FxKind kind, int value, int *n);    /* when it is one of several, their names in files; NULL when it is a number */
Fx fx_usual(FxKind kind);
void fx_tidy(Fx *f);                    /* every value within its limits */
Effects *effects_new(const Effects *like);              /* a copy to be changed; NULL: empty */
Effects *effects_ref(Effects *e);                       /* both accept NULL */
void effects_free(Effects *e);
bool effects_same(const Effects *a, const Effects *b);
bool effects_work(const Effects *e);                    /* does any of them do something? */

#endif
