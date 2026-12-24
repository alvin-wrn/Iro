/* Which graphics cards this device has. */
#ifndef IRO_RENDER_ADAPTERS_H
#define IRO_RENDER_ADAPTERS_H

#include "platform/win.h"
#include "core/base.h"

typedef struct { char name[128]; LUID luid; u64 memory; bool dedicated; } Adapter;
typedef struct { Adapter v[4]; int n; } Adapters;       /* one of each kind at most, the best */

void adapters_find(Adapters *out);                      /* slow: call it from a job */
const Adapter *adapters_get(const Adapters *a, bool dedicated);

/* The card that feeds the screen the window is on. */
bool adapters_of_window(HWND w, LUID *out);

#endif
