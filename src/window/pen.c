#include "window/pen.h"
#include "ui/ui.h"

static float force = 1;
static bool other_end;

static float pressed(const POINTER_PEN_INFO *p)
{
    return p->penMask & PEN_MASK_PRESSURE ? fclamp((float)p->pressure / 1024, 0, 1) : 1;     /* some do not say */
}

void pen_message(HWND h, WPARAM w)
{
    POINTER_PEN_INFO all[64];
    POINTER_INPUT_TYPE type;
    RECT device, screen;
    UINT32 id = GET_POINTERID_WPARAM(w), n = COUNT(all);
    if (!GetPointerType(id, &type) || type != PT_PEN || !GetPointerPenInfoHistory(id, &n, all)) return;
    n = n > COUNT(all) ? COUNT(all) : n;
    if (!n) return;
    force = pressed(&all[0]);
    other_end = (all[0].penFlags & (PEN_FLAG_ERASER | PEN_FLAG_INVERTED)) != 0;
    /* its own units are finer than the pixels of the screen */
    bool fine = GetPointerDeviceRects(all[0].pointerInfo.sourceDevice, &device, &screen) && device.right > device.left && device.bottom > device.top;
    for (int i = (int)n - 1; i >= 0; i--) {             /* the newest comes first */
        const POINTER_INFO *p = &all[i].pointerInfo;
        POINT zero = { 0, 0 };
        if (!(p->pointerFlags & POINTER_FLAG_INCONTACT)) continue;
        ClientToScreen(h, &zero);
        double x = p->ptPixelLocation.x, y = p->ptPixelLocation.y;
        if (fine) {
            double fx = screen.left + (double)(p->ptHimetricLocation.x - device.left) * (screen.right - screen.left) / (device.right - device.left);
            double fy = screen.top + (double)(p->ptHimetricLocation.y - device.top) * (screen.bottom - screen.top) / (device.bottom - device.top);
            if (fabs(fx - x) < 2 && fabs(fy - y) < 2) { x = fx; y = fy; }       /* if both agree on where it is */
        }
        ui_mouse_trail((float)(x - zero.x), (float)(y - zero.y), pressed(&all[i]), other_end);
    }
}

bool pen_is_it(float *pressure, bool *eraser)
{
    bool pen = (GetMessageExtraInfo() & 0xFFFFFF80) == 0xFF515700;          /* so Windows signs them; with 0x80 it is a finger */
    *pressure = pen ? force : 1;
    *eraser = pen && other_end;
    return pen;
}
