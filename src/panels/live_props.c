#include "panels/live_props.h"
#include "app/commands.h"
#include "canvas/ties.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "ui/values.h"

typedef VEC(const char *) Names;

static void send(const Layer *l, const Live *v, bool dragged) { edit_do((Edit){ .kind = EDIT_LAYER_LIVE, .a = 1, .layer = l->id, .live = *v, .gesture = dragged ? ui_gesture() : 0 }); }

float live_props(Rect r, const Project *p, const Canvas *cv, const Layer *l)
{
    static Live v;
    static u32 of;
    float top = r.y0;
    int from = canvas_find_layer(cv, l->live.of);
    if (from < 0) return 0;
    if (of != l->id || !in.down[MOUSE_LEFT]) { v = l->live; of = l->id; }
    Rect row = labelled(&r, tr("live.shows"), 72);
    if (choice_row(ui_id("source", 0), row, cv->layer.v[from].name, NULL, false)) edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = l->live.of });

    /* mirrored in a guide, that says everything else */
    Names names = { 0 };
    VEC(u32) ids = { 0 };
    char (*text)[80] = mem_alloc((size_t)(cv->guide.n + 1) * sizeof *text);
    int at = 0;
    vec_push(&names, tr("links.none"));
    vec_push(&ids, 0);
    for (int i = 0; i < cv->guide.n; i++) {
        End e = { .kind = END_GUIDE, .id = cv->guide.v[i].id };
        if (cv->guide.v[i].shape != GUIDE_LINE) continue;
        if (e.id == v.axis) at = names.n;
        vec_push(&names, ties_name(cv, &e, text[i], sizeof text[i]));
        vec_push(&ids, e.id);
    }
    if (dropdown(ui_id("axis", 0), labelled(&r, tr("live.axis"), 72), names.v, names.n, NULL, &at)) { v.axis = ids.v[at]; send(l, &v, false); }
    mem_free(text);
    vec_free(&names);
    vec_free(&ids);
    if (!v.axis) {
        double k = unit_px(p->unit, p->dpi), most = CANVAS_MOST * 2 / k, x = v.x / k, y = v.y / k, size = v.size * 100;
        int d = unit_decimals(p->unit);
        if (toggle(ui_id("flip", 0), cut_top(&r, dp(20)), tr("live.flip"), &v.flip)) send(l, &v, false);
        cut_top(&r, dp(ROW_GAP));
        row = labelled(&r, tr("live.apart"), 72);
        float half = floorf((rect_w(row) - dp(4)) / 2);
        bool set = number_field(ui_id("x", 0), cut_left(&row, half), &x, -most, most, d, unit_names[p->unit]);
        if (set) v.x = x * k;
        cut_left(&row, dp(4));
        if (number_field(ui_id("y", 0), row, &y, -most, most, d, unit_names[p->unit])) { v.y = y * k; set = true; }
        if (set) send(l, &v, false);
        Values f = values(&r, 2);
        bool moved = value_next(&f, ui_id("turn", 0), tr("transform.angle"), &v.angle, -180, 180, false, "\xC2\xB0");
        if (value_next(&f, ui_id("size", 0), tr("live.size"), &size, 1, 400, true, " %")) { v.size = size / 100; moved = true; }
        if (moved) send(l, &v, true);
    }
    if (button(ui_id("own", 0), cut_top(&r, dp(BUTTON_H)), tr("live.own"), BUTTON_PLAIN, true)) command_run("layer.raster");
    cut_top(&r, dp(ROW_GAP));
    return r.y0 - top;
}
