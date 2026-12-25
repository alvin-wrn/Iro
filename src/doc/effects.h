/* What is done to a layer each time it is shown, without touching its pixels: they
   go one after another, each one over what the one before left. Nobody changes a
   list that is in a layer; another one takes its place. */
#ifndef IRO_DOC_EFFECTS_H
#define IRO_DOC_EFFECTS_H

#include "core/base.h"

typedef enum { FX_BLUR, FX_SHADOW, FX_GLOW, FX_OUTLINE, FX_COLOR, FX_LEVELS, FX_KINDS } FxKind;
enum { BLUR_RADIUS };
enum { SHADOW_DISTANCE, SHADOW_ANGLE, SHADOW_BLUR, SHADOW_GROW, SHADOW_OPACITY };
/* fade: how much of it is lost from one end to the other, along the angle; along: its
   two colours follow that angle too, instead of going from the edge out */
enum { GLOW_SIZE, GLOW_GROW, GLOW_OPACITY, GLOW_ANGLE, GLOW_FADE, GLOW_ALONG, GLOW_INSIDE };
enum { OUTLINE_WIDTH, OUTLINE_OPACITY, OUTLINE_INSIDE };
enum { COLOR_WARMTH, COLOR_TINT, COLOR_EXPOSURE, COLOR_CONTRAST, COLOR_SATURATION };
/* what was black, middle (its gamma) and white, and what black and white become; of 255 */
enum { LEVELS_BLACK, LEVELS_MIDDLE, LEVELS_WHITE, LEVELS_DARKEST, LEVELS_LIGHTEST };
#define FX_VALUES 7
#define FX_MOST 16                      /* in a layer */

/* What each value is, for files, for the panel and to keep it in its place. */
typedef struct { const char *id; float lo, hi, usual, curve; const char *unit; } FxValue;      /* lo == hi: a yes or no */
typedef struct { const char *id; int values, colors; FxValue value[FX_VALUES]; u32 color[2]; } FxInfo;
extern const FxInfo fx_info[FX_KINDS];  /* the texts are "fx.<id>" and "fx.<id>.<value>" */

typedef struct { FxKind kind; bool off; float v[FX_VALUES]; u32 color[2]; } Fx;       /* 0xFFRRGGBB */
typedef struct { volatile long refs; int n; Fx v[FX_MOST]; } Effects;

Fx fx_usual(FxKind kind);
void fx_tidy(Fx *f);                    /* every value within its limits */
Effects *effects_new(const Effects *like);              /* a copy to be changed; NULL: empty */
Effects *effects_ref(Effects *e);                       /* both accept NULL */
void effects_free(Effects *e);
bool effects_same(const Effects *a, const Effects *b);
bool effects_work(const Effects *e);                    /* does any of them do something? */

#endif
