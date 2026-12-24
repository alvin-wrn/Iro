#include "platform/power.h"
#include "platform/win.h"

Power power_now(void)
{
    SYSTEM_POWER_STATUS s;
    Power p = { false, true, false, -1 };
    if (!GetSystemPowerStatus(&s)) return p;
    p.battery = !(s.BatteryFlag & 128) && s.BatteryFlag != 255;
    p.plugged = s.ACLineStatus != 0;
    p.saver = s.SystemStatusFlag == 1;
    if (p.battery && s.BatteryLifePercent <= 100) p.percent = s.BatteryLifePercent;
    return p;
}
