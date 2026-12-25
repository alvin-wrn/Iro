/* Turning and scaling a layer by numbers, seen while they change. */
#include "app/app.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "i18n/lang.h"
#include "media/media.h"
#include "ui/dialog.h"
#include "ui/values.h"

static double angle, wide, high;
static bool keep, smooth, sent;
static u32 gesture, layer;

static void show(void)
{
    sent = true;
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .layer = layer, .b = smooth, .m = { angle, wide / 100, high / 100 }, .gesture = gesture });
}

static void view(Rect c, void *user)
{
    (void)user;
    if (!project_canvas()) { dialog_close(); return; }
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    Rect row = cut_top(&c, dp(ROW_H)), link = cut_right(&row, dp(ROW_H));
    cut_right(&row, dp(8));
    float half = floorf((rect_w(row) - dp(16)) / 2);
    bool new_ = value_field(ui_id("angle", 0), rect(row.x0, row.y1 + dp(ROW_GAP), half, dp(ROW_H)), tr("transform.angle"), &angle, -180, 180, false, "\xC2\xB0");
    double w = wide, h = high;
    if (value_field(ui_id("w", 0), cut_left(&row, half), tr("size.width"), &w, 1, 400, true, " %")) {
        if (keep) high = fmin(400, fmax(1, high * w / wide));
        wide = w;
        new_ = true;
    }
    cut_left(&row, dp(16));
    if (value_field(ui_id("h", 0), row, tr("size.height"), &h, 1, 400, true, " %")) {
        if (keep) wide = fmin(400, fmax(1, wide * h / high));
        high = h;
        new_ = true;
    }
    if (icon_button(ui_id("keep", 0), link, "link", tr("size.keep"), keep)) keep = !keep;
    cut_top(&c, dp(ROW_H + 2 * ROW_GAP));
    new_ |= toggle(ui_id("smooth", 0), cut_top(&c, dp(20)), tr("transform.smooth"), &smooth);
    if (new_) show();
    Answer a = dialog_foot(foot, tr("apply"), true, tr("transform.reset"));
    if (a == DIALOG_THIRD) { angle = 0; wide = high = 100; show(); }
    if (a == DIALOG_NO && sent) paint_undo();
    if (a == DIALOG_YES || a == DIALOG_NO) { dialog_close(); placed_forget(); }
}

void transform_dialog(void)
{
    if (!project_canvas()) return;
    angle = 0;
    wide = high = 100;
    keep = smooth = true;
    sent = false;
    gesture = 0x80000000u | doc_new_id();       /* never one of the mouse */
    layer = canvas_layer(project_canvas())->id;
    dialog_open("transform.free", 420, 186, view, NULL);
    dialog_aside();
}