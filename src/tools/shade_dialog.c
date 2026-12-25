#include "tools/shade_dialog.h"
#include "app/app.h"
#include "core/str.h"
#include "doc/paint.h"
#include "doc/shade.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "tools/tool.h"
#include "ui/dialog.h"
#include "ui/widgets.h"

#define FINE 480                        /* of the picture of how it paints */

typedef struct { u32 layer; char name[64]; Shade shade; int columns, rows; bool any; } Found;

static struct {
    Found *of;
    Nib *nib;
    double columns, rows;
    bool keep, stale;
    double apart;
    u32 tex[2], rev, epoch, back;
} now;

/* ---- what is seen ---- */

static u32 board(int x, int y) { return (x + y) & 1 ? theme.raised : color_mix(theme.raised, theme.surface, .45f); }

static void pictures(void)
{
    if (!now.stale && now.epoch == texture_epoch() && now.back == theme.raised) return;
    const Shade *s = &now.of->shade;
    if (now.stale || !now.nib) {
        nib_free(now.nib);
        now.nib = shade_nib(s, (int)now.columns, (int)now.rows);
        now.apart = shade_apart(s, now.nib);
    }
    const Nib *n = now.nib;
    double most = fmax((s->box[2] - s->box[0]) * s->aspect, s->box[3] - s->box[1]);
    int w = imax(1, (int)((s->box[2] - s->box[0]) * s->aspect * FINE / most)), h = imax(1, (int)((s->box[3] - s->box[1]) * FINE / most));
    u32 *px = mem_alloc((size_t)imax(w * h, n->w * n->h) * sizeof *px);
    for (int y = 0; y < n->h; y++) for (int x = 0; x < n->w; x++) px[y * n->w + x] = color_mix(board(x, y), theme.text, (float)n->at[y * n->w + x] / 255);
    for (int i = 0; i < 2; i++) if (!now.tex[i]) now.tex[i] = texture_new();
    texture_set(now.tex[0], n->w, n->h, 1, px);
    float step = (float)n->w / (float)w;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float grow[2], paints, is = nib_field(n, ((float)x + .5f) * step, ((float)y + .5f) * (float)n->h / (float)h, grow, &paints), slope = hypotf(grow[0], grow[1]) * step;
        is = slope > 1e-6f ? fclamp((is - NIB_EDGE) / slope + .5f, 0, 1) : is > NIB_EDGE;
        px[y * w + x] = color_mix(theme.surface, theme.text, is * paints);
    }
    texture_set(now.tex[1], w, h, 1, px);
    mem_free(px);
    now.rev++;
    now.stale = false;
    now.epoch = texture_epoch();
    now.back = theme.raised;
}

static void shown(Rect r, int which, const char *name)
{
    const Shade *s = &now.of->shade;
    Rect t = cut_bottom(&r, dp(20));
    float w = (float)((s->box[2] - s->box[0]) * s->aspect), h = (float)(s->box[3] - s->box[1]), k = fmin2(rect_w(r) / w, rect_h(r) / h);
    w *= k;
    h *= k;
    draw_image(rect(floorf(r.x0 + (rect_w(r) - w) / 2), floorf(r.y0 + (rect_h(r) - h) / 2), w, h), (Rect){ 0, 0, 1, 1 }, now.tex[which], now.rev, !which);
    draw_text(t, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, name);
}

/* ---- */

static void leave(void)
{
    if (now.of) { shade_free(&now.of->shade); mem_free(now.of); }
    nib_free(now.nib);
    now.of = NULL;
    now.nib = NULL;
}

static void view(Rect c, void *user)
{
    (void)user;
    const Shade *s = &now.of->shade;
    double ratio = (s->box[2] - s->box[0]) * s->aspect / (s->box[3] - s->box[1]);
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    cut_bottom(&c, dp(12));
    Rect says = cut_bottom(&c, dp(18)), row = cut_bottom(&c, dp(ROW_H));
    cut_bottom(&c, dp(12));
    float half = floorf((rect_w(c) - dp(16)) / 2);
    pictures();
    Rect left = cut_left(&c, half);
    cut_left(&c, dp(16));
    shown(left, 0, tr("shade.matrix"));
    shown(c, 1, tr("shade.paints"));

    if (icon_button(ui_id("keep", 0), cut_right(&row, dp(ROW_H)), "link", tr("size.keep"), now.keep)) {
        now.keep = !now.keep;
        if (now.keep) { now.rows = fmin(NIB_MOST, fmax(1, floor(now.columns / ratio + .5))); now.stale = true; }
    }
    cut_right(&row, dp(6));
    bool same = (int)now.columns == now.of->columns && (int)now.rows == now.of->rows;
    if (button(ui_id("auto", 0), cut_right(&row, button_width(tr("shade.auto"))), tr("shade.auto"), BUTTON_PLAIN, !same)) { now.columns = now.of->columns; now.rows = now.of->rows; now.stale = now.keep = true; }
    cut_right(&row, dp(12));
    Rect t = cut_left(&row, dp(76));
    field_name(t, tr("nib.points"));
    Rect first = cut_left(&row, floorf((rect_w(row) - dp(16)) / 2));
    if (number_field(ui_id("columns", 0), first, &now.columns, 1, NIB_MOST, 0, "")) {
        now.stale = true;
        if (now.keep) now.rows = fmin(NIB_MOST, fmax(1, floor(now.columns / ratio + .5)));
    }
    draw_text(cut_left(&row, dp(16)), ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, "\xC3\x97");
    if (number_field(ui_id("rows", 0), row, &now.rows, 1, NIB_MOST, 0, "")) {
        now.stale = true;
        if (now.keep) now.columns = fmin(NIB_MOST, fmax(1, floor(now.rows * ratio + .5)));
    }
    if (now.stale) ui_dirty_all();
    char text[120];
    snprintf(text, sizeof text, tr("shade.like"), fmax(0, 100 - now.apart * 100));
    draw_text(says, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, text);

    Answer a = dialog_foot(foot, tr("shade.use"), now.nib->reach > 0, NULL);
    if (a == DIALOG_YES) tool_brush_shape(nib_ref(now.nib), shade_reach(s, now.nib), now.of->name);
    if (a == DIALOG_YES || a == DIALOG_NO) { dialog_close(); leave(); }
}

static void found(void *arg)
{
    Found *f = arg;
    if (!f->any || dialog_is_open()) {
        if (!f->any) notice_say(tr("shade.nothing"), true);
        shade_free(&f->shade);
        mem_free(f);
        return;
    }
    leave();
    now.of = f;
    now.columns = f->columns;
    now.rows = f->rows;
    now.keep = now.stale = true;
    dialog_open("shade.title", 620, 440, view, NULL);
    ui_dirty_all();
}

static void look(Project *p, void *user)
{
    Found *f = user;
    for (int i = 0; p && i < p->canvas.n; i++) {
        const Canvas *c = p->canvas.v[i];
        int k = canvas_find_layer(c, f->layer);
        if (k < 0) continue;
        f->any = shade_take(c, &c->layer.v[k], p->aspect, &f->shade);
        if (f->any) shade_points(&f->shade, &f->columns, &f->rows);
        break;
    }
    project_free(p);
    jobs_to_ui(found, f);
}

void shade_dialog(void)
{
    const Canvas *c = project_canvas();
    if (!c) return;
    Found *f = mem_alloc(sizeof *f);
    f->layer = canvas_layer(c)->id;
    str_copy(f->name, sizeof f->name, canvas_layer(c)->name);
    paint_freeze(look, f);
}
