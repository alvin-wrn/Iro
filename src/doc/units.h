/* Lengths on paper and on the screen. */
#ifndef IRO_DOC_UNITS_H
#define IRO_DOC_UNITS_H

#include "core/base.h"

typedef enum { UNIT_PX, UNIT_MM, UNIT_CM, UNIT_IN, UNIT_PT, UNIT_PC, UNIT_COUNT } Unit;

extern const char *const unit_names[UNIT_COUNT];        /* "px", "mm"... the same in every language */
double unit_px(Unit u, double dpi);                     /* pixels in one of them */
int unit_decimals(Unit u);
Unit unit_find(const char *name);

#endif
