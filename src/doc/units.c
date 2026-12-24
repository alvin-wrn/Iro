#include "doc/units.h"

const char *const unit_names[UNIT_COUNT] = { "px", "mm", "cm", "in", "pt", "pc" };

double unit_px(Unit u, double dpi)
{
    static const double per_inch[UNIT_COUNT] = { 0, 25.4, 2.54, 1, 72, 6 };
    return u == UNIT_PX ? 1 : dpi / per_inch[u];
}

int unit_decimals(Unit u)
{
    static const int n[UNIT_COUNT] = { 0, 1, 2, 3, 1, 2 };
    return n[u];
}

Unit unit_find(const char *s)
{
    for (int i = 0; i < UNIT_COUNT; i++) if (!strcmp(unit_names[i], s)) return (Unit)i;
    return UNIT_PX;
}
