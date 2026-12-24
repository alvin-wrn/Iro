/* One more canvas, or another size for the one there is. */
#include "app/app.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "tools/color.h"
#include "ui/dialog.h"
#include "ui/widgets.h"

#define LABEL 84.f

static char name[64];
static double w, h, ratio;              /* in the unit of the project */
static bool keep;
static int paper, corner;               /* corner: which of nine places of the new one keeps the old one */

static bool begin(void)
{
    const Project *p = project_current();
    const Canvas *c = project_canvas();
    if (!c) return false;
    double k = unit_px(p->unit, p->dpi);
    w = c->w / k;
    h = c->h / k;
    ratio = w / h;
    keep = false;
    corner = 4;
    paper = !c->paper ? 0 : c->paper == 0xFFFFFFFF ? 1 : c->paper == 0xFF000000 ? 2 : 3;
    return true;
}

static void size(Rect *c, const Project *p)
{
    double most = CANVAS_MOST / unit_px(p->unit, p->dpi);
    int d = unit_decimals(p->unit);
    const char *unit = unit_names[p->unit];
    Rect r = labelled(c, tr("size.width"), LABEL), link = cut_right(&r, dp(ROW_H));
    if (icon_button(ui_id("keep", 0), link, "link", tr("size.keep"), keep)) { keep = !keep; ratio = w / h; }
    cut_right(&r, dp(4));
    if (number_field(ui_id("w", 0), r, &w, .01, most, d, unit) && keep) h = w / ratio;
    r = labelled(c, tr("size.height"), LABEL);
    cut_right(&r, dp(ROW_H + 4));
    if (number_field(ui_id("h", 0), r, &h, .01, most, d, unit) && keep) w = h * ratio;
}

static int px(double v, const Project *p) { return iclamp((int)(v * unit_px(p->unit, p->dpi) + .5), 1, CANVAS_MOST); }

static void add_view(Rect c, void *user)
{
    (void)user;
    static const u32 papers[] = { 0, 0xFFFFFFFF, 0xFF000000 };
    const Project *p = project_current();
    if (!p) { dialog_close(); return; }
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    text_field(ui_id("name", 0), labelled(&c, tr("project.name"), LABEL), name, sizeof name, ALIGN_LEFT);
    size(&c, p);
    const char *names[] = { tr("paper.none"), tr("paper.white"), tr("paper.black"), tr("paper.color") };
    dropdown(ui_id("paper", 0), labelled(&c, tr("paper"), LABEL), names, 4, NULL, &paper);
    Answer a = dialog_foot(foot, tr("project.create"), true, NULL);
    if (a == DIALOG_STAY) return;
    dialog_close();
    if (a != DIALOG_YES) return;
    char layer[64];
    snprintf(layer, sizeof layer, "%s 1", tr("layer"));
    edit_do((Edit){ .kind = EDIT_CANVAS_ADD, .made = canvas_make(name[0] ? name : tr("canvas"), px(w, p), px(h, p), paper == 3 ? color_rgb() : papers[paper], layer) });
}

static void size_view(Rect c, void *user)
{
    (void)user;
    const Project *p = project_current();
    const Canvas *cv = project_canvas();
    if (!cv) { dialog_close(); return; }
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    size(&c, p);
    Rect r = c;
    cut_top(&r, dp(2));
    draw_text(cut_left(&(Rect){ r.x0, r.y0, r.x1, r.y0 + dp(ROW_H) }, dp(LABEL)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr("size.anchor"));
    r.x0 += dp(LABEL);
    float s = dp(22), g = dp(2);
    for (int i = 0; i < 9; i++) {
        Rect b = rect(r.x0 + (float)(i % 3) * (s + g), r.y0 + (float)(i / 3) * (s + g), s, s);
        Act a = ui_act(ui_id("corner", i), b);
        draw_rect(b, dp(2), i == corner ? theme.accent : a.hot ? theme.hover : theme.raised);
        if (a.clicked) { corner = i; ui_dirty_all(); }
    }
    Answer a = dialog_foot(foot, tr("apply"), true, NULL);
    if (a == DIALOG_STAY) return;
    dialog_close();
    if (a != DIALOG_YES) return;
    int nw = px(w, p), nh = px(h, p);
    edit_do((Edit){ .kind = EDIT_CANVAS_SIZE, .a = nw, .b = nh, .c = (nw - cv->w) * (corner % 3) / 2, .d = (nh - cv->h) * (corner / 3) / 2 });
}

void canvas_dialog_add(void)
{
    if (!begin()) return;
    snprintf(name, sizeof name, "%s %d", tr("canvas"), project_current()->canvas.n + 1);
    dialog_open("image.add", 340, 206, add_view, NULL);
}

void canvas_dialog_size(void) { if (begin()) dialog_open("image.size", 340, 220, size_view, NULL); }
