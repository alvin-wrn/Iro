/* Selecting: a rectangle, an ellipse, by hand and by colour. The four share their options. */
#include "canvas/ants.h"
#include "canvas/assist.h"
#include "canvas/snap.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "tools/tool.h"
#include "ui/widgets.h"

static int way = WAY_NEW;
static double feather, tolerance = 32, by = 4;
static bool touching = true, all_layers;

static struct {
    bool on, moved, shifting;           /* shifting: what is selected goes with the mouse */
    SelectWay way;
    SelectKind kind;
    float x0, y0, x1, y1, sx, sy;
    u32 gesture;
    VEC(Pt) pt;
} drag;

static void place(const ToolEvent *e, float *x, float *y)
{
    const Canvas *c = project_canvas();
    *x = e->x;
    *y = e->y;
    if (drag.kind == SELECT_LASSO || !c) return;
    if (assist.snap) snap_point(c, view_reach(assist.range), x, y);
    *x = floorf(*x + .5f);
    *y = floorf(*y + .5f);
}

static void down(const ToolEvent *e, void *user)
{
    const Canvas *c = project_canvas();
    if (!c) return;
    drag.kind = (SelectKind)(intptr_t)user;
    drag.way = e->shift && e->alt ? WAY_CROSS : e->shift ? WAY_ADD : e->alt ? WAY_TAKE : (SelectWay)way;
    if (drag.kind == SELECT_WAND) {
        edit_select((Selection){ .kind = SELECT_WAND, .way = drag.way, .box = { e->x, e->y }, .by = tolerance * 2.55, .feather = feather, .touching = touching, .all = all_layers }, 0);
        return;
    }
    drag.on = true;
    drag.moved = false;
    drag.gesture = ui_gesture();
    drag.sx = e->sx;
    drag.sy = e->sy;
    drag.shifting = drag.way == WAY_NEW && c->selected && cover_at(c->selected, (int)floorf(e->x), (int)floorf(e->y)) > 127;
    place(e, &drag.x0, &drag.y0);
    drag.x1 = drag.x0;
    drag.y1 = drag.y0;
    drag.pt.n = 0;
    vec_push(&drag.pt, ((Pt){ e->x, e->y }));
}

static void move(const ToolEvent *e, void *user)
{
    (void)user;
    if (!drag.on) return;
    if (!drag.moved && hypotf(e->sx - drag.sx, e->sy - drag.sy) < dp(3)) return;
    drag.moved = true;
    if (drag.shifting) {
        double dx = floor(e->x - drag.pt.v[0].x + .5), dy = floor(e->y - drag.pt.v[0].y + .5);
        if (e->shift) { if (fabs(dx) > fabs(dy)) dy = 0; else dx = 0; }
        edit_select((Selection){ .kind = SELECT_SHIFT, .box = { dx, dy } }, drag.gesture);
        return;
    }
    if (drag.kind == SELECT_LASSO) {
        const Pt *last = &drag.pt.v[drag.pt.n - 1];
        if (hypotf(e->x - last->x, e->y - last->y) * view_now.zoom >= 1.5f) vec_push(&drag.pt, ((Pt){ e->x, e->y }));
        return;
    }
    place(e, &drag.x1, &drag.y1);
    /* the same size at both sides, if the key was not down to add */
    if (e->shift && drag.way != WAY_ADD && drag.way != WAY_CROSS) {
        float w = drag.x1 - drag.x0, h = drag.y1 - drag.y0, m = fmax2(fabsf(w), fabsf(h));
        drag.x1 = drag.x0 + (w < 0 ? -m : m);
        drag.y1 = drag.y0 + (h < 0 ? -m : m);
    }
}

static void up(const ToolEvent *e, void *user)
{
    (void)e; (void)user;
    if (!drag.on) return;
    drag.on = false;
    if (drag.shifting && drag.moved) return;
    if (!drag.moved) {                  /* a click lets it go */
        if (drag.way == WAY_NEW) edit_select((Selection){ .kind = SELECT_NONE }, 0);
        return;
    }
    Selection s = { .kind = drag.kind, .way = drag.way, .box = { drag.x0, drag.y0, drag.x1, drag.y1 }, .feather = feather };
    if (drag.kind == SELECT_LASSO) for (int i = 0; i < drag.pt.n; i++) vec_push(&s.pt, drag.pt.v[i]);
    edit_select(s, 0);
}

static void over(const ToolEvent *e, bool here, void *user)
{
    (void)e; (void)here; (void)user;
    if (!drag.on || !drag.moved || drag.shifting) return;
    float along = 0;
    if (drag.kind == SELECT_LASSO) {
        for (int i = 0; i < drag.pt.n; i++) {
            const Pt *a = &drag.pt.v[i], *b = &drag.pt.v[(i + 1) % drag.pt.n];
            ants_line(view_x(a->x, a->y), view_y(a->x, a->y), view_x(b->x, b->y), view_y(b->x, b->y), &along);
        }
        return;
    }
    float x0 = drag.x0, y0 = drag.y0, x1 = drag.x1, y1 = drag.y1;
    if (drag.kind == SELECT_RECT) {
        const float at[5][2] = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 }, { x0, y0 } };
        for (int i = 0; i < 4; i++) ants_line(view_x(at[i][0], at[i][1]), view_y(at[i][0], at[i][1]), view_x(at[i + 1][0], at[i + 1][1]), view_y(at[i + 1][0], at[i + 1][1]), &along);
        return;
    }
    float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = fabsf(x1 - x0) / 2, ry = fabsf(y1 - y0) / 2;
    int n = iclamp((int)(sqrtf(fmax2(rx * view_aspect(), ry) * view_now.zoom) * 8), 16, 256);
    float px = view_x(cx + rx, cy), py = view_y(cx + rx, cy);
    for (int i = 1; i <= n; i++) {
        float a = (float)i * 2 * IRO_PI / (float)n, x = cx + rx * cosf(a), y = cy + ry * sinf(a), qx = view_x(x, y), qy = view_y(x, y);
        ants_line(px, py, qx, qy, &along);
        px = qx;
        py = qy;
    }
}

static void leave(void *user) { (void)user; drag.on = false; }

static float options(Rect r, void *user)
{
    float y = r.y0;
    bool wand = (SelectKind)(intptr_t)user == SELECT_WAND, any = project_canvas() && project_canvas()->selected;
    static const char *const icons[WAYS] = { "select-new", "select-add", "select-take", "select-cross" }, *const tips[WAYS] = { "select.new", "select.add", "select.take", "select.cross" };
    Rect row = cut_top(&r, dp(ROW_H));
    for (int i = 0; i < WAYS; i++) {
        if (icon_button(ui_id("way", i), cut_left(&row, dp(28)), icons[i], tr(tips[i]), way == i)) way = i;
        cut_left(&row, dp(2));
    }
    cut_top(&r, dp(ROW_GAP));
    slider(ui_id("feather", 0), cut_top(&r, dp(ROW_H)), tr("select.feather"), &feather, 0, 250, 2.5, " px");
    cut_top(&r, dp(ROW_GAP));
    if (wand) {
        slider(ui_id("tolerance", 0), cut_top(&r, dp(ROW_H)), tr("select.tolerance"), &tolerance, 0, 100, 1.5, " %");
        cut_top(&r, dp(ROW_GAP));
        toggle(ui_id("touching", 0), cut_top(&r, dp(20)), tr("select.touching"), &touching);
        toggle(ui_id("all", 0), cut_top(&r, dp(20)), tr("select.all.layers"), &all_layers);
        cut_top(&r, dp(ROW_GAP));
    }
    /* what there is already */
    cut_top(&r, dp(6));
    slider(ui_id("by", 0), cut_top(&r, dp(ROW_H)), tr("select.edge"), &by, 1, 250, 2.5, " px");
    cut_top(&r, dp(ROW_GAP));
    static const char *const names[3] = { "select.grow", "select.shrink", "select.soften" };
    Rect line = cut_top(&r, dp(BUTTON_H));
    float w = floorf((rect_w(line) - 2 * dp(ROW_GAP)) / 3);
    for (int i = 0; i < 3; i++) {
        if (button(ui_id("edge", i), cut_left(&line, w), tr(names[i]), BUTTON_PLAIN, any)) edit_select((Selection){ .kind = i == 2 ? SELECT_FEATHER : SELECT_GROW, .by = i == 1 ? -by : by }, 0);
        cut_left(&line, dp(ROW_GAP));
    }
    cut_top(&r, dp(8));
    cut_top(&r, draw_paragraph(r, TEXT_SMALL, theme.muted, tr("tool.select.hint"), true));
    return r.y0 - y;
}

void tool_select_register(void)
{
    static const struct { SelectKind kind; const char *id, *icon; int key; } all[] = {
        { SELECT_RECT, "select", "select-rect", 'M' }, { SELECT_ELLIPSE, "select-ellipse", "select-ellipse", 'O' },
        { SELECT_LASSO, "lasso", "lasso", 'L' }, { SELECT_WAND, "wand", "wand", 'U' },
    };
    for (int i = 0; i < COUNT(all); i++) {
        Tool t = { .family = TOOLS_CHOOSE, .key = all[i].key, .cursor = CURSOR_CROSS, .down = down, .move = move, .up = up, .options = options, .over = over, .leave = leave, .every = true, .user = (void *)(intptr_t)all[i].kind };
        snprintf(t.id, sizeof t.id, "%s", all[i].id);
        snprintf(t.name, sizeof t.name, "tool.%s", all[i].id);
        snprintf(t.icon, sizeof t.icon, "%s", all[i].icon);
        tool_add(&t);
    }
}
