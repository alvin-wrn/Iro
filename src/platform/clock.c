#include "platform/clock.h"
#include "platform/win.h"

double clock_now(void)
{
    static double period;
    LARGE_INTEGER t;
    if (period == 0) {
        QueryPerformanceFrequency(&t);
        period = 1.0 / (double)t.QuadPart;
    }
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * period;
}
