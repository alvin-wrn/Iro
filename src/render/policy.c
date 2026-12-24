#include "render/device.h"

RenderMode policy_choose(RenderMode asked, bool dedicated, bool integrated, ScreenCard screen, Power p, bool remote, RenderWhy *why)
{
    *why = WHY_CHOSEN;
    if (asked == MODE_CPU) return MODE_CPU;
    if (asked == MODE_DEDICATED && dedicated) return MODE_DEDICATED;
    if (asked == MODE_INTEGRATED && integrated) return MODE_INTEGRATED;

    if (!dedicated && !integrated) { *why = WHY_NO_GPU; return MODE_CPU; }
    /* over a remote desktop every changed pixel travels anyway */
    if (remote) { *why = WHY_REMOTE; return MODE_CPU; }
    if (dedicated != integrated) { *why = WHY_ONLY; return dedicated ? MODE_DEDICATED : MODE_INTEGRATED; }
    /* The card that feeds the screen is always awake and its pixels need no trip.
       The other one goes to sleep between two clicks and takes up to seconds to
       come back, however fast it is. */
    *why = WHY_SCREEN;
    if (screen == SCREEN_DEDICATED) return MODE_DEDICATED;
    if (screen == SCREEN_INTEGRATED) return MODE_INTEGRATED;
    if (p.saver) { *why = WHY_SAVER; return MODE_INTEGRATED; }
    if (p.battery && !p.plugged) { *why = WHY_BATTERY; return MODE_INTEGRATED; }
    *why = WHY_PLUGGED;
    return MODE_DEDICATED;
}