#include "doc/units.h"
#include "core/str.h"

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

bool unit_read(const char *text, Unit own, double dpi, double whole, bool percent, double *px)
{
    char s[64], *end;
    str_copy(s, sizeof s, text);
    for (char *q = s; *q; q++) { if (*q == ',') *q = '.'; if (*q >= 'A' && *q <= 'Z') *q = (char)(*q + 32); }
    double v = strtod(s, &end), k = percent ? whole / 100 : unit_px(own, dpi);
    if (end == s || !isfinite(v)) return false;
    while (*end == ' ') end++;
    size_t n = strlen(end);
    while (n && end[n - 1] == ' ') end[--n] = 0;
    if (!strcmp(end, "%")) k = whole / 100;
    for (int i = 0; i < UNIT_COUNT; i++) if (!strcmp(end, unit_names[i])) k = unit_px((Unit)i, dpi);
    *px = v * k;
    return true;
}
