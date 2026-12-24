/* Chooses who draws, changes it while the program runs, and falls back when a
   device fails. The first frame is always drawn by the processor, so the window
   never waits for a graphics card to wake up. */
#ifndef IRO_RENDER_DEVICE_H
#define IRO_RENDER_DEVICE_H

#include "platform/power.h"
#include "render/adapters.h"
#include "render/render.h"

typedef enum { MODE_AUTO, MODE_DEDICATED, MODE_INTEGRATED, MODE_CPU, MODE_COUNT } RenderMode;

/* Why the automatic mode chose what it chose; also the key of its text. */
typedef enum { WHY_CHOSEN, WHY_PLUGGED, WHY_BATTERY, WHY_SAVER, WHY_REMOTE, WHY_ONLY, WHY_NO_GPU, WHY_FAILED, WHY_STARTING, WHY_COUNT } RenderWhy;

/* The decision alone, without touching anything. never MODE_AUTO. */
RenderMode policy_choose(RenderMode asked, bool dedicated, bool integrated, Power power, bool remote, RenderWhy *why);

/* changed() is called on the interface thread when everything has to be drawn again. */
void device_start(HWND window, RenderMode mode, void (*changed)(void));
void device_stop(void);
void device_set_mode(RenderMode mode);
void device_power_changed(void);
void device_resize(int w, int h);
void device_draw(const Frame *f);

RenderMode device_mode(void);           /* what was asked for */
RenderMode device_active(void);         /* what is drawing now */
RenderWhy device_why(void);
const char *device_name(void);          /* of the graphics card, or "" */
bool device_known(void);                /* the cards have been looked for already */
bool device_available(RenderMode mode);
const Adapters *device_adapters(void);
u64 device_memory(void);

#endif
