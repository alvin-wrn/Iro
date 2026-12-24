/* Sizes that somebody else decided: what a new project can start from. */
#ifndef IRO_APP_PRESETS_H
#define IRO_APP_PRESETS_H

#include "doc/document.h"

typedef struct {
    const char *name;           /* a key of the texts, or the name itself */
    double w, h;                /* in that unit; in "ratio", only the proportion */
    Unit unit;
    double dpi;
    ColorMode mode;
    double aspect;              /* of its pixels; 0: square */
} Preset;

typedef struct { const char *name; const Preset *v; int n; bool ratio; } PresetGroup;

extern const PresetGroup preset_groups[];
extern const int preset_group_count;

#endif
