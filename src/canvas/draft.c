#include "canvas/draft.h"
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "canvas/snap.h"

#define KEYBOARD 0x6D1DEu               /* who has it while something is being drawn */

/* Of a Bezier curve pt has the points as the curve wants them, with what pulls after each one. */
static struct {
    bool on, pulling;
    DraftWay way;
    VEC(double) pt;                     /* x, y */
    double x, y;                        /* where the next one would be */
    float sx, sy;                       /* where the button went down */
    double turned, last;                /* how much the end of an arc went around, and where it was */
} d;

static int count(void) { return d.pt.n / 2; }
static double *at(int i) { return &d.pt.v[i * 2]; }
static void add(double x, double y) { vec_push(&d.pt, x); vec_push(&d.pt, y); }
static bool curved(void) { return d.way >= DRAFT_THROUGH; }
static int wanted(void) { return d.way == DRAFT_LINE || d.way == DRAFT_CIRCLE || d.way == DRAFT_CIRCLE_2 ? 2 : curved() ? INT_MAX : 3; }

bool draft_on(void) { return d.on; }
int draft_count(void) { return !d.on ? 0 : d.way == DRAFT_BEZIER ? (count() + 1) / 3 : count(); }

static void stop(void)
{
    d.on = d.pulling = false;
    d.pt.n = 0;
    if (ui_focus() == KEYBOARD) ui_set_focus(0);
    snap_release();
    ui_dirty_all();
}

/* Where the pointer is, with the help of the magnet, of Shift and of whole pixels. */
static void look(void)
{
    const Canvas *c = project_canvas();
    const double aspect = project_current()->aspect;
    float x = view_back_x(in.x, in.y), y = view_back_y(in.x, in.y);
    d.x = floor(x + .5);
    d.y = floor(y + .5);
    float mx = x, my = y;
    if (!in.alt) snap_point(c, view_reach(assist.range), &mx, &my);
    if (mx != x) d.x = mx;
    if (my != y) d.y = my;
    int from = d.way == DRAFT_BEZIER ? d.pulling ? count() - 1 : count() - 2 : d.way == DRAFT_ARC_CENTER ? 0 : count() - 1;
    if (in.shift && d.on && from >= 0 && from < count()) {
        /* from the last one, every 15 degrees */
        Guide g = guide_line(at(from)[0], at(from)[1], floor(guide_angle_to(at(from)[0], at(from)[1], aspect, x, y) / 15 + .5) * 15);
        if (guide_tidy(&g)) guide_closest(&g, aspect, x, y, &d.x, &d.y);
    }
    if (curved() && draft_count() > 2 && !d.pulling && hypotf(view_x(at(0)[0], at(0)[1]) - in.x, view_y(at(0)[0], at(0)[1]) - in.y) < dp(8)) { d.x = at(0)[0]; d.y = at(0)[1]; }
    if (d.way == DRAFT_ARC_CENTER && count() == 2) {
        double now = guide_angle_to(at(0)[0], at(0)[1], aspect, d.x, d.y), step = fmod(now - d.last + 540, 360) - 180;
        d.turned = fmod(d.turned + step, 360);
        d.last = now;
    }
}

/* What it would be with one more place there. It holds its curve. */
static bool shape(Guide *g, bool more, double x, double y, bool closed)
{
    double aspect = project_current()->aspect;
    int n = count() + more;
    if (curved()) {
        static const CurveKind kinds[3] = { CURVE_THROUGH, CURVE_SMOOTH, CURVE_BEZIER };
        double (*pt)[2] = mem_alloc((size_t)(n + 4) * sizeof *pt);
        memcpy(pt, d.pt.v, (size_t)count() * sizeof *pt);
        if (more) { pt[n - 1][0] = x; pt[n - 1][1] = y; }
        if (d.way == DRAFT_BEZIER && more) { pt[n][0] = pt[n - 1][0]; pt[n][1] = pt[n - 1][1]; n++; }     /* what would pull towards it, and itself */
        if (d.way == DRAFT_BEZIER && closed) { for (int k = 0; k < 2; k++) pt[n][k] = 2 * pt[0][k] - pt[1][k]; n++; }
        *g = (Guide){ .shape = GUIDE_CURVE, .curve = curve_new(kinds[d.way - DRAFT_THROUGH], closed, pt, n) };
        mem_free(pt);
        return guide_tidy(g);
    }
    if (n != wanted()) return false;
    double p[3][2];
    for (int i = 0; i < n; i++) { p[i][0] = i < count() ? at(i)[0] : x; p[i][1] = i < count() ? at(i)[1] : y; }
    double far_ = hypot((p[1][0] - p[0][0]) * aspect, p[1][1] - p[0][1]), angle = guide_angle_to(p[0][0], p[0][1], aspect, p[1][0], p[1][1]);
    if (far_ < 1e-6) return false;
    *g = (Guide){ .shape = GUIDE_ARC, .x = p[0][0], .y = p[0][1], .radius = far_, .sweep = 360 };
    switch (d.way) {
    case DRAFT_LINE: *g = guide_line(p[0][0], p[0][1], angle); return guide_tidy(g);
    case DRAFT_CIRCLE: return guide_tidy(g);
    case DRAFT_CIRCLE_2: g->x = (p[0][0] + p[1][0]) / 2; g->y = (p[0][1] + p[1][1]) / 2; g->radius /= 2; return guide_tidy(g);
    case DRAFT_CIRCLE_3: return guide_arc_through(p, aspect, true, g);
    case DRAFT_ARC_3: { double q[3][2] = { { p[0][0], p[0][1] }, { p[2][0], p[2][1] }, { p[1][0], p[1][1] } }; return guide_arc_through(q, aspect, false, g); }
    default:
        g->angle = d.turned < 0 ? angle + d.turned : angle;
        g->sweep = fabs(d.turned);
        return g->sweep >= 1 && guide_tidy(g);
    }
}

static void finish(bool more, bool closed)
{
    Guide g = { 0 };
    if (shape(&g, more, d.x, d.y, closed)) guides_add(g); else guide_leave(&g);
    stop();
}

void draft_end(bool keep)
{
    if (!d.on) return;
    if (keep && curved()) finish(false, false); else stop();
}

static bool same_place(void)
{
    int i = d.way == DRAFT_BEZIER ? count() - 2 : count() - 1;
    return i >= 0 && hypotf(view_x(at(i)[0], at(i)[1]) - in.x, view_y(at(i)[0], at(i)[1]) - in.y) < dp(4);
}

static void put(void)
{
    if (count() + 1 == wanted()) {
        Guide g = { 0 };
        if (shape(&g, true, d.x, d.y, false)) { guides_add(g); stop(); } else guide_leave(&g);
        return;
    }
    add(d.x, d.y);
    if (d.way == DRAFT_ARC_CENTER && count() == 2) { d.turned = 0; d.last = guide_angle_to(at(0)[0], at(0)[1], project_current()->aspect, d.x, d.y); }
}

void draft_down(DraftWay way)
{
    if (!project_canvas()) return;
    if (!d.on) {
        d.pt.n = 0;
        d.way = way;
        d.pulling = false;
        assist.guides = true;
        look();
        d.on = true;
        ui_set_focus(KEYBOARD);
    } else look();
    d.sx = in.x;
    d.sy = in.y;
    if (!curved()) { if (!same_place()) put(); return; }
    if (count() && same_place()) { if (in.clicks == 2) finish(false, false); return; }
    if (draft_count() > 2 && d.x == at(0)[0] && d.y == at(0)[1]) {
        finish(false, true);
        return;
    }
    if (d.way == DRAFT_BEZIER) {
        if (count()) add(d.x, d.y);     /* what pulls before it */
        add(d.x, d.y);
        add(d.x, d.y);                  /* and after it: it goes with the mouse until the button is up */
        d.pulling = true;
    } else add(d.x, d.y);
}

void draft_move(void)
{
    if (!d.on || !d.pulling) return;
    int n = count();
    double *a = at(n - 2), *after = at(n - 1);
    look();
    after[0] = d.x;
    after[1] = d.y;
    if (n > 2) { double *before = at(n - 3); for (int k = 0; k < 2; k++) before[k] = 2 * a[k] - after[k]; }
}

void draft_up(void)
{
    if (!d.on) return;
    if (d.pulling) { d.pulling = false; return; }
    /* dragging is two clicks */
    if (!curved() && count() == 1 && hypotf(in.x - d.sx, in.y - d.sy) > dp(5)) { look(); put(); }
}

static void keys(void)
{
    if (ui_key_hit(VK_ESCAPE)) stop();
    else if (ui_key_hit(VK_RETURN)) draft_end(true);
    else if (ui_key_hit(VK_BACK)) {
        int less = d.way == DRAFT_BEZIER ? count() > 2 ? 3 : 2 : 1;
        d.pt.n = imax(0, d.pt.n - less * 2);
        if (!d.pt.n) stop();
        ui_dirty_all();
    }
}

static void say(const Guide *g, bool whole)
{
    const Project *p = project_current();
    char s[120];
    int n = count();
    if (whole && g->shape == GUIDE_LINE) snprintf(s, sizeof s, "%s   %.1f\xC2\xB0", guides_text(p, hypot((d.x - at(0)[0]) * p->aspect, d.y - at(0)[1])), g->angle);
    else if (whole && g->shape == GUIDE_ARC) {
        snprintf(s, sizeof s, "R %s", guides_text(p, g->radius));
        size_t k = strlen(s);
        if (g->sweep < 360) snprintf(s + k, sizeof s - k, "   %.1f\xC2\xB0", g->sweep);
    } else if (!n) return;
    else {
        snprintf(s, sizeof s, "%s, ", guides_text(p, d.x));
        size_t k = strlen(s);
        snprintf(s + k, sizeof s - k, "%s", guides_text(p, d.y));
    }
    guides_label(s);
}

void draft_draw(bool here)
{
    if (d.on && !project_canvas()) stop();
    if (d.on && !ui_focus() && !in.down[MOUSE_LEFT]) ui_set_focus(KEYBOARD);         /* back from a field of a panel */
    if (d.on && ui_focus() == KEYBOARD) keys();
    if (!d.on) return;
    if (here && !d.pulling) look();
    if (!here) snap_release();
    const double aspect = project_current()->aspect;
    Guide g = { 0 };
    bool closes = curved() && draft_count() > 2 && d.x == at(0)[0] && d.y == at(0)[1];
    /* while something pulls, the curve is up to that point */
    bool whole = (here || curved()) && shape(&g, here && !d.pulling && !closes, d.x, d.y, here && closes);
    if (whole) guides_shape(&g, aspect, theme.accent);
    else if (here && count() && !d.pulling) guides_thread(at(count() - 1)[0], at(count() - 1)[1], d.x, d.y, theme.accent);
    for (int i = 0; i < count(); i++) {
        bool pulls = d.way == DRAFT_BEZIER && i % 3 != 0;
        if (d.way == DRAFT_SMOOTH && i) guides_thread(at(i - 1)[0], at(i - 1)[1], at(i)[0], at(i)[1], theme.accent);
        if (pulls && i % 3 == 1) guides_thread(at(i - 1)[0], at(i - 1)[1], at(i)[0], at(i)[1], theme.accent);
        if (pulls && i % 3 == 2 && i + 1 < count()) guides_thread(at(i + 1)[0], at(i + 1)[1], at(i)[0], at(i)[1], theme.accent);
        guides_dot(at(i)[0], at(i)[1], pulls ? 3 : 4, theme.accent);
    }
    if (here) { guides_dot(d.x, d.y, 3, theme.text); say(&g, whole); }
    guide_leave(&g);
}
