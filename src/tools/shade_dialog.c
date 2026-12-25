#include "tools/shade_dialog.h"
#include "app/app.h"
#include "core/str.h"
#include "doc/paint.h"
#include "doc/pieces.h"
#include "doc/shade.h"
#include "doc/stamp.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "tools/tool.h"
#include "ui/dialog.h"
#include "ui/widgets.h"

typedef struct { u32 layer; char name[64]; Shade shade; bool any; } Found;

static struct {
    Found *of;
    Nib *nib;
    Stamp stamp;
    double simple;                      /* % */
    bool stale;
    double apart;
    u32 tex[2], rev, epoch, back;
    int w, h;
} now;

/* ---- what is seen ---- */

/* The nearest curves are as near as the picture can say, and the farthest are forty times as far. */
static double near_(void) { return SHADE_NEAR * pow(40, now.simple / 100); }

static float across(const Shade *s) { return (float)((s->box[2] - s->box[0]) * s->aspect / shade_half(s)); }
static float along(const Shade *s) { return (float)((s->box[3] - s->box[1]) / shade_half(s)); }

static void pictures(int w, int h)
{
    const Shade *s = &now.of->shade;
    if (!now.stale && now.epoch == texture_epoch() && now.back == theme.raised && now.w == w && now.h == h) return;
    if (now.stale || !now.nib) {
        nib_free(now.nib);
        now.nib = shade_curved(s, near_());
        now.apart = shade_apart(s, now.nib);
    }
    const Nib *n = now.nib;
    u8 *in_ = mem_alloc((size_t)w * (size_t)h);
    u32 *px = mem_alloc((size_t)w * (size_t)h * sizeof *px);
    double k = w / (double)across(s);
    pieces_mask(n->form, k, w / 2., h / 2., (Mask){ in_, w, h, w });
    for (int i = 0; i < w * h; i++) px[i] = color_mix(theme.raised, theme.text, .45f * (float)in_[i] / 255);
    for (int i = 0; i < 2; i++) if (!now.tex[i]) now.tex[i] = texture_new();
    texture_set(now.tex[0], w, h, 1, px);
    float wide = (float)fmax(1e-9, nib_wide(n)), cx = (float)(n->x0 + n->cx * n->cell), cy = (float)(n->y0 + n->cy * n->cell);
    stamp_make(&now.stamp, now.nib, (float)(wide * k));
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
        px[y * w + x] = color_mix(theme.raised, theme.text, stamp_at(&now.stamp, (((float)x + .5f - (float)w / 2) / (float)k - cx) / wide, (((float)y + .5f - (float)h / 2) / (float)k - cy) / wide));
    texture_set(now.tex[1], w, h, 1, px);
    mem_free(px);
    mem_free(in_);
    now.rev++;
    now.stale = false;
    now.epoch = texture_epoch();
    now.back = theme.raised;
    now.w = w;
    now.h = h;
}

static void shown(Rect r, int which, const char *name, float w, float h)
{
    const Shade *s = &now.of->shade;
    Rect t = cut_bottom(&r, dp(20)), at = rect(floorf(r.x0 + (rect_w(r) - w) / 2), floorf(r.y0 + (rect_h(r) - h) / 2), w, h);
    draw_image(at, (Rect){ 0, 0, 1, 1 }, now.tex[which], now.rev, true);
    draw_text(t, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, name);
    const Form *f = now.nib->form;
    if (which || f->nodes > 1500) return;
    float k = w / across(s), q = dp(f->nodes > 200 ? 1.5f : 2.5f);
    for (int i = 0; i < f->nodes; i++) {
        float x = (at.x0 + at.x1) / 2 + (float)f->node[i].p[NODE_AT][0] * k, y = (at.y0 + at.y1) / 2 + (float)f->node[i].p[NODE_AT][1] * k;
        draw_rect((Rect){ x - q, y - q, x + q, y + q }, form_smooth(f, i) ? q : 0, theme.accent);
    }
}

/* ---- */

static void leave(void)
{
    if (now.of) { shade_free(&now.of->shade); mem_free(now.of); }
    nib_free(now.nib);
    stamp_free(&now.stamp);
    now.of = NULL;
    now.nib = NULL;
}

static void view(Rect c, void *user)
{
    (void)user;
    const Shade *s = &now.of->shade;
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    cut_bottom(&c, dp(12));
    Rect says = cut_bottom(&c, dp(18)), row = cut_bottom(&c, dp(ROW_H));
    cut_bottom(&c, dp(12));
    float half = floorf((rect_w(c) - dp(16)) / 2), k = fmin2(half / across(s), (rect_h(c) - dp(20)) / along(s));
    float w = fmax2(1, floorf(across(s) * k)), h = fmax2(1, floorf(along(s) * k));
    pictures((int)w, (int)h);
    Rect left = cut_left(&c, half);
    cut_left(&c, dp(16));
    char text[120];
    snprintf(text, sizeof text, tr("shade.outline"), now.nib->form->nodes);
    shown(left, 0, text, w, h);
    shown(c, 1, tr("shade.paints"), w, h);

    field_name(cut_left(&row, dp(90)), tr("shade.simple"));
    if (number_field(ui_id("simple", 0), cut_left(&row, dp(90)), &now.simple, 0, 100, 0, "%")) { now.stale = true; ui_dirty_all(); }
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
    now.simple = 20;
    now.stale = true;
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
