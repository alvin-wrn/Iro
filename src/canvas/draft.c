#include "canvas/draft.h"
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "canvas/snap.h"
#include "canvas/ties.h"
#include "doc/rig.h"
#include "i18n/lang.h"

#define KEYBOARD 0x6D1DEu               /* who has it while something is being drawn */

/* Of a Bezier curve pt has the points as the curve wants them, with what pulls after each one. */
static struct {
    bool on, pulling;
    DraftWay way;
    VEC(double) pt;                     /* x, y */
    double x, y;                        /* where the next one would be */
    float sx, sy;                       /* where the button went down */
    double turned, last;                /* how much the end of an arc went around, and where it was */
    End end;                            /* what the next one would be on, or its kind is END_KINDS */
    VEC(End) ends;                      /* and those there are */
    char typed[2][16];                  /* how long and at which angle, or how wide and how high */
    int field;
} d;
DraftOptions draft = { .tie = true, .length = 200, .sides = 6 };

static int count(void) { return d.pt.n / 2; }
static double *at(int i) { return &d.pt.v[i * 2]; }
static void add(double x, double y) { vec_push(&d.pt, x); vec_push(&d.pt, y); }
static bool curved(void) { return d.way >= DRAFT_THROUGH && d.way <= DRAFT_BEZIER; }
static bool boxed(void) { return d.way == DRAFT_RECT || d.way == DRAFT_RECT_CENTER; }
static int wanted(void) { return d.way == DRAFT_LINE || d.way == DRAFT_CIRCLE || d.way == DRAFT_CIRCLE_2 || d.way >= DRAFT_RECT ? 2 : curved() ? INT_MAX : 3; }
/* Numbers may be written for the second place. */
static bool measured(void) { return d.on && count() == 1 && wanted() == 2; }

bool draft_on(void) { return d.on; }
int draft_count(void) { return !d.on ? 0 : d.way == DRAFT_BEZIER ? (count() + 1) / 3 : count(); }

static void stop(void)
{
    d.on = d.pulling = false;
    d.pt.n = d.ends.n = 0;
    memset(d.typed, 0, sizeof d.typed);
    d.field = 0;
    if (ui_focus() == KEYBOARD) ui_set_focus(0);
    snap_release();
    ui_dirty_all();
}

/* What was written, in pixels or degrees. */
static bool written(int i, double *v)
{
    const Project *p = project_current();
    char *end;
    if (!d.typed[i][0]) return false;
    if (i == 0 || boxed()) return unit_read(d.typed[i], p->unit, p->dpi, 0, false, v) && *v > 0;
    *v = strtod(d.typed[i], &end);
    return end != d.typed[i];
}

/* What is said with numbers goes before where the pointer is. */
static void obey(void)
{
    const double aspect = project_current()->aspect, *o = at(0);
    double a, b;
    if (!measured()) return;
    if (boxed()) {
        double k = d.way == DRAFT_RECT_CENTER ? .5 : 1;
        bool wide = written(0, &a), high = written(1, &b);
        if (wide) d.x = o[0] + (d.x < o[0] ? -a : a) * k;
        if (high) d.y = o[1] + (d.y < o[1] ? -b : b) * k;
        if (in.shift && !wide && !high) { b = fmax(fabs(d.x - o[0]), fabs(d.y - o[1])); d.x = o[0] + (d.x < o[0] ? -b : b); d.y = o[1] + (d.y < o[1] ? -b : b); }
        if (wide || high || in.shift) d.end.kind = END_KINDS;
        return;
    }
    Guide g = guide_line(o[0], o[1], guide_angle_to(o[0], o[1], aspect, d.x, d.y));
    bool line = d.way == DRAFT_LINE, long_ = written(0, &a), turned = line && written(1, &b);
    if (line && !draft.endless && draft.fixed && !long_) { a = draft.length; long_ = true; }
    if (!long_ && !turned) return;
    if (!long_) a = hypot((d.x - o[0]) * aspect, d.y - o[1]);
    if (turned) g.angle = b;
    guide_point(&g, aspect, a, &d.x, &d.y);
    d.end.kind = END_KINDS;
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
    d.end.kind = END_KINDS;
    if (!in.alt) { snap_point(c, view_reach(assist.range), &mx, &my); d.end = snap_hold().end; }
    if (mx != x) d.x = mx;
    if (my != y) d.y = my;
    int from = d.way == DRAFT_BEZIER ? d.pulling ? count() - 1 : count() - 2 : d.way == DRAFT_ARC_CENTER ? 0 : count() - 1;
    if (in.shift && d.on && from >= 0 && from < count() && !boxed()) {
        d.end.kind = END_KINDS;
        /* from the last one, every 15 degrees */
        Guide g = guide_line(at(from)[0], at(from)[1], floor(guide_angle_to(at(from)[0], at(from)[1], aspect, x, y) / 15 + .5) * 15);
        if (guide_tidy(&g)) guide_closest(&g, aspect, x, y, &d.x, &d.y);
    }
    if (curved() && draft_count() > 2 && !d.pulling && hypotf(view_x(at(0)[0], at(0)[1]) - in.x, view_y(at(0)[0], at(0)[1]) - in.y) < dp(8)) { d.x = at(0)[0]; d.y = at(0)[1]; }
    obey();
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
    case DRAFT_LINE: *g = draft.endless ? guide_line(p[0][0], p[0][1], angle) : guide_between(aspect, p[0][0], p[0][1], p[1][0], p[1][1]); return guide_tidy(g);
    case DRAFT_CIRCLE: case DRAFT_POLYGON: return guide_tidy(g);
    case DRAFT_CIRCLE_2: g->x = (p[0][0] + p[1][0]) / 2; g->y = (p[0][1] + p[1][1]) / 2; g->radius /= 2; return guide_tidy(g);
    case DRAFT_CIRCLE_3: return guide_arc_through(p, aspect, true, g);
    case DRAFT_ARC_3: { double q[3][2] = { { p[0][0], p[0][1] }, { p[2][0], p[2][1] }, { p[1][0], p[1][1] } }; return guide_arc_through(q, aspect, false, g); }
    default:
        g->angle = d.turned < 0 ? angle + d.turned : angle;
        g->sweep = fabs(d.turned);
        return g->sweep >= 1 && guide_tidy(g);
    }
}

/* The corners of a rectangle that is being drawn. */
static void box_of(double o[4])
{
    const double *a = at(0);
    bool middle = d.way == DRAFT_RECT_CENTER;
    o[0] = middle ? 2 * a[0] - d.x : a[0];
    o[1] = middle ? 2 * a[1] - d.y : a[1];
    o[2] = d.x;
    o[3] = d.y;
}

static void join(Rig *o, int i, u32 id, int key)
{
    const End *e = i < d.ends.n ? &d.ends.v[i] : &d.end;
    if (!draft.tie || e->kind == END_KINDS) return;
    vec_push(o, ((Edit){ .kind = EDIT_RELATION_ADD, .relation = { .id = doc_new_id(), .kind = REL_JOIN, .a = *e, .b = { .kind = END_GUIDE, .id = id, .part = key }, .value = NAN } }));
}

/* Tied to what its places are on: a line by both ends; what cannot change its shape, only by one place. */
static void make(Guide g)
{
    double v;
    bool line = g.shape == GUIDE_LINE, fixed = line && g.length && (draft.fixed || written(0, &v));
    Rig o = { 0 };
    u32 id = rig_line(&o, g, fixed);
    if (line) {
        join(&o, 0, id, g.length ? KEY_START : 0);
        if (!fixed) join(&o, 1, id, g.length ? KEY_END : 0);
    } else if (g.shape == GUIDE_CURVE) join(&o, 0, id, KEY_POINT);
    else if (d.way == DRAFT_CIRCLE || d.way == DRAFT_ARC_CENTER) join(&o, 0, id, KEY_CENTER);
    assist.guides = true;
    rig_do(&o);
    ties_pick((End){ .kind = END_GUIDE, .id = id }, false);
    double x, y;
    bool goes_on = line && g.length && draft.chain && guide_key(&g, project_current()->aspect, KEY_END, &x, &y);
    stop();
    if (!goes_on) return;
    d.on = true;
    add(x, y);
    vec_push(&d.ends, ((End){ .kind = END_GUIDE, .id = id, .part = KEY_END }));
    ui_set_focus(KEYBOARD);
}

/* A shape of several guides. False when it is nothing yet. */
static bool make_rig(void)
{
    const Project *p = project_current();
    Rig o = { 0 };
    double b[4];
    bool done;
    box_of(b);
    if (boxed()) done = rig_rectangle(&o, p, tr("guide.rectangle"), b[0], b[1], b[2], b[3], d.way == DRAFT_RECT_CENTER);
    else done = rig_polygon(&o, p, tr("guide.polygon"), at(0)[0], at(0)[1], d.x, d.y, draft.sides);
    if (!done) { vec_free(&o); return false; }
    /* its sides go around from the upper left corner */
    int corner = b[1] > b[3] ? b[0] > b[2] ? 2 : 3 : b[0] > b[2] ? 1 : 0;
    if (d.way == DRAFT_RECT) { join(&o, 0, o.v[corner].guide.id, KEY_START); join(&o, 1, o.v[(corner + 2) % 4].guide.id, KEY_START); }
    else if (boxed()) join(&o, 0, o.v[4].guide.id, KEY_MIDDLE);
    else join(&o, 0, o.v[0].guide.id, KEY_CENTER);
    u32 id = o.v[0].guide.id;
    assist.guides = true;
    rig_do(&o);
    ties_pick((End){ .kind = END_GUIDE, .id = id }, false);
    stop();
    return true;
}

static void finish(bool more, bool closed)
{
    Guide g = { 0 };
    if (shape(&g, more, d.x, d.y, closed)) make(g); else { guide_leave(&g); stop(); }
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
        if (d.way >= DRAFT_RECT) { make_rig(); return; }
        if (shape(&g, true, d.x, d.y, false)) make(g); else guide_leave(&g);
        return;
    }
    add(d.x, d.y);
    vec_push(&d.ends, d.end);
    if (d.way == DRAFT_ARC_CENTER && count() == 2) { d.turned = 0; d.last = guide_angle_to(at(0)[0], at(0)[1], project_current()->aspect, d.x, d.y); }
}

void draft_down(DraftWay way)
{
    if (!project_canvas()) return;
    if (!d.on) {
        d.pt.n = d.ends.n = 0;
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
    if (!count()) vec_push(&d.ends, d.end);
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
    if (!curved() && count() == 1 && in.x != d.sx && hypotf(in.x - d.sx, in.y - d.sy) > dp(5)) { look(); put(); }
}

static void keys(void)
{
    for (const char *t = in.text; *t && measured(); t++) {
        char *to = d.typed[d.field];
        size_t n = strlen(to);
        if (((*t >= '0' && *t <= '9') || *t == '.' || *t == ',' || (*t == '-' && !n && d.field && !boxed())) && n + 1 < sizeof d.typed[0]) { to[n] = (char)(*t == ',' ? '.' : *t); to[n + 1] = 0; ui_dirty_all(); }
    }
    char *typed = d.typed[d.field];
    if (ui_key_hit(VK_ESCAPE)) stop();
    else if (measured() && (d.way == DRAFT_LINE || boxed()) && ui_key_hit(VK_TAB)) { d.field ^= 1; ui_dirty_all(); }
    else if (measured() && typed[0] && ui_key_hit(VK_BACK)) { typed[strlen(typed) - 1] = 0; ui_dirty_all(); }
    else if (measured() && (d.typed[0][0] || d.typed[1][0]) && ui_key_hit(VK_RETURN)) { look(); put(); }
    else if (ui_key_hit(VK_RETURN)) draft_end(true);
    else if (ui_key_hit(VK_BACK)) {
        int less = d.way == DRAFT_BEZIER ? count() > 2 ? 3 : 2 : 1;
        d.pt.n = imax(0, d.pt.n - less * 2);
        if (d.ends.n > count()) d.ends.n = count();
        if (!d.pt.n) stop();
        ui_dirty_all();
    }
}

static void say(const Guide *g, bool whole)
{
    const Project *p = project_current();
    char s[120];
    int n = count();
    if (measured() && (d.typed[0][0] || d.typed[1][0] || d.field)) {        /* what is being written */
        const char *unit = unit_names[p->unit];
        double w = fabs(d.x - at(0)[0]), h = fabs(d.y - at(0)[1]), k = d.way == DRAFT_RECT_CENTER ? 2 : 1;
        char a[48], b[48];
        if (d.typed[0][0]) snprintf(a, sizeof a, "%s%s %s", d.typed[0], d.field ? "" : "|", unit); else snprintf(a, sizeof a, "%s%s", d.field ? "" : "| ", guides_text(p, boxed() ? w * k : hypot(w * p->aspect, h)));
        if (d.way != DRAFT_LINE && !boxed()) { guides_label(a); return; }
        if (d.typed[1][0]) snprintf(b, sizeof b, "%s%s%s%s", d.typed[1], d.field ? "|" : "", boxed() ? " " : "\xC2\xB0", boxed() ? unit : "");
        else if (boxed()) snprintf(b, sizeof b, "%s%s", d.field ? "| " : "", guides_text(p, h * k));
        else snprintf(b, sizeof b, "%s%.1f\xC2\xB0", d.field ? "| " : "", guide_angle_to(at(0)[0], at(0)[1], p->aspect, d.x, d.y));
        snprintf(s, sizeof s, "%s   %s", a, b);
        guides_label(s);
        return;
    }
    if (measured() && boxed()) {
        double b[4];
        box_of(b);
        snprintf(s, sizeof s, "%s \xC3\x97 ", guides_text(p, fabs(b[2] - b[0])));
        size_t k = strlen(s);
        snprintf(s + k, sizeof s - k, "%s", guides_text(p, fabs(b[3] - b[1])));
    } else if (whole && g->shape == GUIDE_LINE) snprintf(s, sizeof s, "%s   %.1f\xC2\xB0", guides_text(p, hypot((d.x - at(0)[0]) * p->aspect, d.y - at(0)[1])), g->angle);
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
    if (here && measured() && boxed()) {
        double b[4];
        box_of(b);
        for (int i = 0; i < 4; i++) {
            const int k = (i + 1) % 4;          /* clockwise: 0 1, 2 1, 2 3, 0 3 */
            Guide side = guide_between(aspect, b[i == 1 || i == 2 ? 2 : 0], b[i > 1 ? 3 : 1], b[k == 1 || k == 2 ? 2 : 0], b[k > 1 ? 3 : 1]);
            if (side.length) guides_shape(&side, aspect, theme.accent);
        }
        if (d.way == DRAFT_RECT_CENTER) guides_thread(b[0], b[1], b[2], b[3], theme.accent);
    }
    bool whole = (here || curved()) && !boxed() && shape(&g, here && !d.pulling && !closes, d.x, d.y, here && closes);
    if (whole && d.way == DRAFT_POLYGON) {
        double from = guide_angle_to(g.x, g.y, aspect, d.x, d.y), x0 = d.x, y0 = d.y, x1, y1;
        for (int i = 1; i <= draft.sides; i++, x0 = x1, y0 = y1) {
            guide_point(&g, aspect, from + 360. * i / draft.sides, &x1, &y1);
            Guide side = guide_between(aspect, x0, y0, x1, y1);
            guides_shape(&side, aspect, theme.accent);
        }
        guides_shape(&g, aspect, color_alpha(theme.accent, .4f));
    } else if (whole) guides_shape(&g, aspect, theme.accent);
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
