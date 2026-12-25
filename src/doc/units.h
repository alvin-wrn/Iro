/* Lengths on paper and on the screen. */
#ifndef IRO_DOC_UNITS_H
#define IRO_DOC_UNITS_H

#include "core/base.h"

typedef enum { UNIT_PX, UNIT_MM, UNIT_CM, UNIT_IN, UNIT_PT, UNIT_PC, UNIT_COUNT } Unit;

extern const char *const unit_names[UNIT_COUNT];        /* "px", "mm"... the same in every language */
double unit_px(Unit u, double dpi);                     /* pixels in one of them */
int unit_decimals(Unit u);
Unit unit_find(const char *name);
/* What was written, to pixels: a number of own, or with its unit, "2 in"; with % it is of whole
   pixels, and so is a number alone when percent. False when it is not one. */
bool unit_read(const char *s, Unit own, double dpi, double whole, bool percent, double *px);

#endif
