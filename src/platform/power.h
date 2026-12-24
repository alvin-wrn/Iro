/* Where the electricity comes from. */
#ifndef IRO_PLATFORM_POWER_H
#define IRO_PLATFORM_POWER_H

#include "core/base.h"

typedef struct {
    bool battery;       /* the device has one */
    bool plugged;
    bool saver;         /* the battery saver of Windows is on */
    int percent;        /* -1: unknown */
} Power;

Power power_now(void);

#endif
