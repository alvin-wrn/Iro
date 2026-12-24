#include "render/device.h"
#include "test.h"

int main(void)
{
    const Power mains = { false, true, false, -1 }, plugged = { true, true, false, 80 }, battery = { true, false, false, 80 }, saver = { true, false, true, 15 };
    RenderWhy w;
    CHECK(policy_choose(MODE_AUTO, true, true, SCREEN_UNKNOWN, plugged, false, &w) == MODE_DEDICATED && w == WHY_PLUGGED);
    CHECK(policy_choose(MODE_AUTO, true, true, SCREEN_UNKNOWN, mains, false, &w) == MODE_DEDICATED);
    CHECK(policy_choose(MODE_AUTO, true, true, SCREEN_UNKNOWN, battery, false, &w) == MODE_INTEGRATED && w == WHY_BATTERY);
    CHECK(policy_choose(MODE_AUTO, true, true, SCREEN_UNKNOWN, saver, false, &w) == MODE_INTEGRATED && w == WHY_SAVER);
    CHECK(policy_choose(MODE_AUTO, true, false, SCREEN_UNKNOWN, battery, false, &w) == MODE_DEDICATED && w == WHY_ONLY);
    CHECK(policy_choose(MODE_AUTO, false, true, SCREEN_UNKNOWN, plugged, false, &w) == MODE_INTEGRATED && w == WHY_ONLY);
    CHECK(policy_choose(MODE_AUTO, false, false, SCREEN_UNKNOWN, plugged, false, &w) == MODE_CPU && w == WHY_NO_GPU);
    CHECK(policy_choose(MODE_AUTO, true, true, SCREEN_UNKNOWN, plugged, true, &w) == MODE_CPU && w == WHY_REMOTE);
    /* two cards: the one that feeds the screen, whatever the power */
    CHECK(policy_choose(MODE_AUTO, true, true, SCREEN_INTEGRATED, plugged, false, &w) == MODE_INTEGRATED && w == WHY_SCREEN);
    CHECK(policy_choose(MODE_AUTO, true, true, SCREEN_DEDICATED, battery, false, &w) == MODE_DEDICATED && w == WHY_SCREEN);
    CHECK(policy_choose(MODE_DEDICATED, true, true, SCREEN_INTEGRATED, plugged, false, &w) == MODE_DEDICATED && w == WHY_CHOSEN);
    /* what the user asks for wins, whatever the battery, while it exists */
    CHECK(policy_choose(MODE_DEDICATED, true, true, SCREEN_UNKNOWN, saver, true, &w) == MODE_DEDICATED && w == WHY_CHOSEN);
    CHECK(policy_choose(MODE_INTEGRATED, true, true, SCREEN_UNKNOWN, plugged, false, &w) == MODE_INTEGRATED && w == WHY_CHOSEN);
    CHECK(policy_choose(MODE_CPU, true, true, SCREEN_UNKNOWN, plugged, false, &w) == MODE_CPU && w == WHY_CHOSEN);
    CHECK(policy_choose(MODE_DEDICATED, false, true, SCREEN_UNKNOWN, plugged, false, &w) == MODE_INTEGRATED && w == WHY_ONLY);
    CHECK(policy_choose(MODE_DEDICATED, false, false, SCREEN_UNKNOWN, plugged, false, &w) == MODE_CPU && w == WHY_NO_GPU);
    return REPORT("policy");
}
