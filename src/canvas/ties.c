#include "canvas/ties.h"
#include "app/commands.h"
#include "canvas/aims.h"
#include "canvas/assist.h"
#include "canvas/guides.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "platform/clock.h"
#include "app/app.h"
#include "script/session.h"
#include "ui/widgets.h"

#define DEG (3.14159265358979323846 / 180)

Ties ties = { .way = TIE_POINTER };
const char *const angle_units[ANGLE_UNITS] = { "\xC2\xB0", "rad", "gon", "rev" };

/* Where each one was drawn the last time, to know which one the mouse is on. */
typedef struct { u32 id; Rect r; bool number; } Label;
static VEC(Label) labels;
static u32 writing;             /* its value is being written */
static bool begin_writing;
static char typed[64];          /* what was written before its field was there */
static bool accepted;           /* and it was all */

double angle_in(AngleUnit u)
{
    static const double v[ANGLE_UNITS] = { 1, 180 / 3.14159265358979323846, .9, 360 };
    return v[u];
}

/* ---- choosing ---- */

static bool same(const End *a, EndKind kind, u32 id) { return a->kind == kind && a->id == id; }

void ties_pick(End e, bool more)
{
    int at = -1;
    for (int i = 0; i < ties.n; i++) if (same(&ties.pick[i], e.kind, e.id) && ties.pick[i].part == e.part) at = i;
    bool was = at >= 0;
    if (!more) ties.n = 0;
    else if (was) {
        if (!at) ties.pick[0] = ties.pick[1];
        ties.n--;
        ui_dirty_all();
        return;
    }
    if (ties.n == 2) { ties.pick[0] = ties.pick[1]; ties.n = 1; }
    ties.pick[ties.n++] = e;
    ties.chosen = 0;
    ui_dirty_all();
}

bool ties_picked(EndKind kind, u32 id)
{
    for (int i = 0; i < ties.n; i++) if (same(&ties.pick[i], kind, id)) return true;
    return false;
}

static const Guide *guide_of(const Canvas *c, const End *e)
{
    int i = e->kind == END_GUIDE ? canvas_find_guide(c, e->id) : -1;
    return i < 0 ? NULL : &c->guide.v[i];
}

static bool there(const Canvas *c, const End *e) { return e->kind == END_ORIGIN || e->kind == END_CANVAS || (e->kind == END_LAYER ? canvas_find_layer(c, e->id) >= 0 : guide_of(c, e) != NULL); }

bool ties_pair(const Canvas *c, End *a, End *b)
{
    for (int i = ties.n - 1; i >= 0; i--) if (!there(c, &ties.pick[i])) { ties.pick[i] = ties.pick[1]; ties.n--; }
    if (ties.n < 2) return false;
    *a = ties.pick[0];
    *b = ties.pick[1];
    return true;
}

/* A line, straight, and where it goes. */
static bool line_of(const Canvas *c, const End *e, double *angle)
{
    Aim m;
    if (!aims_find(c, project_current()->aspect, e, &m) || !m.line || m.g.shape != GUIDE_LINE) return false;
    *angle = m.g.angle;
    return true;
}

static bool is_point(const Canvas *c, const End *e) { double a; return !line_of(c, e, &a); }

bool ties_join(const Project *p, const Canvas *c, RelationKind kind, End a, End b)
{
    Relation r = { .kind = kind, .a = a, .b = b, .value = NAN };
    return !(a.kind == b.kind && a.id == b.id && a.part == b.part) && relation_tidy(c, p->aspect, &r) && (r.kind == kind || kind == REL_DISTANCE);
}

bool ties_can(const Project *p, const Canvas *c, RelationKind kind)
{
    End a, b;
    return c && ties_pair(c, &a, &b) && ties_join(p, c, kind, a, b);
}

static u32 waiting[2];          /* the relations whose values are written next, one after the other */
static double asked;

void ties_add(const Project *p, const Canvas *c, RelationKind kind)
{
    Edit e = { .kind = EDIT_RELATION_ADD, .relation = { .kind = kind, .value = NAN }, .b = 4, .c = 4 };
    if (!ties_can(p, c, kind) || !ties_pair(c, &e.relation.a, &e.relation.b)) return;
    bool free = kind == REL_DISTANCE && is_point(c, &e.relation.a) && is_point(c, &e.relation.b);
    bool same_ = e.relation.a.kind == END_GUIDE && same(&e.relation.b, END_GUIDE, e.relation.a.id);     /* how long it is */
    waiting[0] = waiting[1] = 0;
    e.gesture = 0x80000000u | doc_new_id();             /* both are undone together */
    e.relation.id = doc_new_id();
    if (kind == REL_DISTANCE || kind == REL_ANGLE) waiting[0] = e.relation.id;
    double from, to;
    if (waiting[0] && line_of(c, &e.relation.a, &from) && line_of(c, &e.relation.b, &to)) {          /* the narrow one of the two angles */
        double v = fmod(to - from + 720, 180);
        e.relation.inside = v > 90 && v < 179.99;
    }
    if (free && !same_ && ties.way != TIE_STRAIGHT) e.relation.along = ties.way == TIE_Y ? ALONG_Y : ALONG_X;
    assist.guides = assist.ties = true;
    edit_do(e);
    if (free && !same_ && (ties.way == TIE_BOTH || ties.way == TIE_POINTER)) {
        e.relation.along = ALONG_Y;
        waiting[1] = e.relation.id = doc_new_id();
        edit_do(e);
    }
    asked = clock_now();
}

void ties_put(const Relation *r, const char *text)
{
    Edit e = { .kind = EDIT_RELATION_ADD, .relation = *r, .b = 4, .c = 4 };
    e.relation.id = doc_new_id();
    e.relation.value = NAN;
    waiting[0] = e.relation.id;
    waiting[1] = 0;
    accepted = false;
    str_copy(typed, sizeof typed, text);
    assist.guides = assist.ties = true;
    edit_do(e);
    asked = clock_now();
}

static const Relation *find(const Canvas *c, u32 id)
{
    for (int i = 0; c && i < c->relation.n; i++) if (c->relation.v[i].id == id) return &c->relation.v[i];
    return NULL;
}

void ties_remove(void) { if (ties.chosen) edit_do((Edit){ .kind = EDIT_RELATION_DELETE, .a = (int)ties.chosen }); ties.chosen = 0; }

void ties_edit(void)
{
    const Relation *r = find(project_canvas(), ties.chosen);
    if (!r || (r->kind != REL_DISTANCE && r->kind != REL_ANGLE)) return;
    writing = r->id;
    begin_writing = true;
    ui_dirty_all();
}

/* ---- in words ---- */

const char *ties_name(const Canvas *c, const End *e, char *out, size_t cap)
{
    const Guide *g = guide_of(c, e);
    if (e->kind == END_LAYER) {
        int i = canvas_find_layer(c, e->id);
        str_copy(out, cap, i < 0 ? "" : c->layer.v[i].name);
    } else if (e->kind != END_GUIDE) str_copy(out, cap, tr("paper"));
    else if (!g) str_copy(out, cap, "");
    else if (g->name[0]) str_copy(out, cap, g->name);
    else snprintf(out, cap, "%s %d", tr(guides_kind(g)), canvas_find_guide(c, e->id) + 1);
    char key[24] = "", part[64];
    if (e->kind == END_GUIDE && e->part >= KEY_POINT) snprintf(part, sizeof part, "%s %d", tr("key.point"), e->part - KEY_POINT + 1);
    else {
        if (e->kind == END_GUIDE && e->part) snprintf(key, sizeof key, "key.%d", e->part);
        if (e->kind == END_LAYER && e->part) snprintf(key, sizeof key, "spot.%d", e->part - 1);
        if (e->kind == END_CANVAS || e->kind == END_ORIGIN) snprintf(key, sizeof key, "spot.%d", e->kind == END_ORIGIN ? 0 : e->part);
        if (!key[0]) return out;
        str_copy(part, sizeof part, tr(key));
    }
    size_t n = strlen(out);
    snprintf(out + n, cap - n, " \xC2\xB7 %s", part);
    return out;
}

const char *ties_icon(const Canvas *c, const Relation *r)
{
    static const char *const names[REL_KINDS] = { "dimension", "angle", "parallel", "perpendicular", "tangent", "coincident", "equal" };
    const Guide *g = guide_of(c, &r->a);
    return r->kind == REL_PARALLEL && g && g->shape == GUIDE_ARC ? "concentric" : names[r->kind];
}

static void number(char *out, size_t cap, double v, int decimals)
{
    snprintf(out, cap, "%.*f", decimals, v);
    char *e = out + strlen(out) - 1;
    if (strchr(out, '.')) { while (*e == '0') *e-- = 0; if (*e == '.') *e = 0; }
}

void ties_text(const Project *p, const Relation *r, char *out, size_t cap)
{
    char s[40];
    if (r->kind == REL_ANGLE) {
        AngleUnit u = (AngleUnit)assist.angle_unit;
        number(s, sizeof s, r->value / angle_in(u), u == ANGLE_DEGREES || u == ANGLE_GRADS ? 2 : 4);
        snprintf(out, cap, "%s%s%s", s, u ? " " : "", angle_units[u]);
        return;
    }
    number(s, sizeof s, r->value / unit_px(p->unit, p->dpi), imax(2, unit_decimals(p->unit)));
    snprintf(out, cap, "%s %s", s, unit_names[p->unit]);
}

void ties_written(const Project *p, const Relation *r, char *out, size_t cap)
{
    StrBuf s = { 0 };
    int i = rules_bind(p->rules, r->id, "value");
    if (i < 0) { ties_text(p, r, out, cap); return; }
    host_show(p, p->rules->bind.v[i].formula, &s);
    str_copy(out, cap, s.n ? s.s : "");
    sb_free(&s);
}

static void refused(bool ok, const char *out, const ScriptError *e, void *user)
{
    char why[256];
    (void)out; (void)user;
    if (ok) return;
    session_why(e, why, sizeof why);
    notice_say(why, true);
}

void ties_write(const Project *p, const Relation *r, const char *text)
{
    double v;
    StrBuf s = { 0 };
    const char *t = text + strspn(text, " ");
    bool formula = strpbrk(t, "*+/()[\"!") || (*t && strchr(t + 1, '-')) || (*t >= 'a' && *t <= 'z') || (*t >= 'A' && *t <= 'Z');
    if (!formula && !ties_read(p, r, text, &v)) return;
    if (!formula && rules_bind(p->rules, r->id, "value") < 0) { edit_do((Edit){ .kind = EDIT_RELATION_VALUE, .a = (int)r->id, .v = v }); return; }
    if (formula) sb_printf(&s, "@%u.value = %s", (unsigned)r->id, text); else sb_printf(&s, "@%u.value = %.12g", (unsigned)r->id, v);
    session_run(s.s, refused, NULL);
    sb_free(&s);
}

/* What 100% of it is: how wide or how high the canvas is. */
static double whole(const Canvas *c, const Relation *r)
{
    const Guide *a = guide_of(c, &r->a), *b = guide_of(c, &r->b), *g = a && a->shape == GUIDE_LINE ? a : b;
    double at;
    bool down = r->along == ALONG_Y || (g && guide_axis(g, &at) == 'y');
    return down ? c->h : c->w;
}

bool ties_read(const Project *p, const Relation *r, const char *text, double *value)
{
    char s[64], *end;
    if (r->kind != REL_ANGLE) return unit_read(text, p->unit, p->dpi, project_canvas() ? whole(project_canvas(), r) : 0, false, value);
    str_copy(s, sizeof s, text);
    for (char *q = s; *q; q++) { if (*q == ',') *q = '.'; if (*q >= 'A' && *q <= 'Z') *q = (char)(*q + 32); }
    double v = strtod(s, &end), k = angle_in((AngleUnit)assist.angle_unit);
    if (end == s || !isfinite(v)) return false;
    while (*end == ' ') end++;
    size_t n = strlen(end);
    while (n && end[n - 1] == ' ') end[--n] = 0;
    for (int i = 0; i < ANGLE_UNITS; i++) if (!strcmp(end, angle_units[i])) k = angle_in((AngleUnit)i);
    if (!strcmp(end, "deg")) k = 1;
    if (!strcmp(end, "grad")) k = angle_in(ANGLE_GRADS);
    if (!strcmp(end, "pi") || !strcmp(end, "pi rad")) k = 180;
    *value = v * k;
    return true;
}

bool ties_blamed(u32 id)
{
    static u32 seen;
    static double since = -100;
    u32 v[BLAMED_MOST], when;
    int n = edit_blamed(v, &when);
    if (when != seen) { seen = when; since = clock_now(); }
    double left = since + 4 - clock_now();
    if (left <= 0) return false;
    ui_wake_after(left);
    for (int i = 0; i < n; i++) if (v[i] == id) return true;
    return false;
}

/* ---- where their numbers are ---- */

/* What a distance goes between, on the window, and the way its number goes away from it. */
typedef struct { float x0, y0, x1, y1, ux, uy, nx, ny, cx, cy, len; bool lines; } Span;

static bool span_of(const Project *p, const Canvas *c, const Relation *r, Span *s)
{
    double at[2][2], a = 0, b = 0;
    if (!relation_place(c, p->aspect, r, at)) return false;
    bool line_a = line_of(c, &r->a, &a), line_b = line_of(c, &r->b, &b);
    *s = (Span){ .x0 = view_x(at[0][0], at[0][1]), .y0 = view_y(at[0][0], at[0][1]), .x1 = view_x(at[1][0], at[1][1]), .y1 = view_y(at[1][0], at[1][1]), .ux = view_now.c, .uy = view_now.s, .lines = line_a && line_b };
    s->len = hypotf(s->x1 - s->x0, s->y1 - s->y0);
    if (s->len > .5f) { s->ux = (s->x1 - s->x0) / s->len; s->uy = (s->y1 - s->y0) / s->len; }
    else if (line_a || line_b) {
        double t = ((line_a ? a : b) - view_now.angle) * DEG;
        s->ux = -(float)sin(t);
        s->uy = -(float)cos(t);
    } else if (r->along == ALONG_Y) { s->ux = -view_now.s; s->uy = view_now.c; }
    s->nx = -s->uy;
    s->ny = s->ux;
    s->cx = (s->x0 + s->x1) / 2;
    s->cy = (s->y0 + s->y1) / 2;
    return true;
}

/* Of an angle: where it begins, as it is seen, and where its lines cross. */
static bool corner_of(const Project *p, const Canvas *c, const Relation *r, float *x, float *y, double *from)
{
    double at[2][2], a = 0, b = 0;
    if (!relation_place(c, p->aspect, r, at)) return false;
    line_of(c, &r->a, &a);
    line_of(c, &r->b, &b);
    *x = view_x(at[0][0], at[0][1]);
    *y = view_y(at[0][0], at[0][1]);
    *from = (r->inside ? b : a) - view_now.angle;
    return true;
}

#define ARC_LEAST 14
static double pointer_angle(float x, float y, float sx, float sy) { return atan2(y - sy, sx - x) / DEG; }

/* The `away` it has if its number is there on the window. */
static double away_at(const Project *p, const Canvas *c, const Relation *r, float sx, float sy)
{
    Span s;
    float x, y;
    double from, v;
    if (r->kind == REL_ANGLE) {
        if (!corner_of(p, c, r, &x, &y, &from)) return r->away;
        double radius = fmax(dp(ARC_LEAST), hypotf(sx - x, sy - y) - dp(18)), middle = from + r->value / 2;
        v = radius / view_now.zoom * (cos((pointer_angle(x, y, sx, sy) - middle) * DEG) < 0 ? -1 : 1);
    } else {
        if (!span_of(p, c, r, &s)) return r->away;
        v = ((sx - s.cx) * s.nx + (sy - s.cy) * s.ny) / view_now.zoom;
        if (fabs(v) * view_now.zoom < dp(4)) v = (v < 0 ? -dp(4) : dp(4)) / view_now.zoom;
    }
    return floor(v * 1e4 + .5) / 1e4;
}

bool ties_aim(const Project *p, const Canvas *c, RelationKind kind, const End *a, const End *b, Relation *out)
{
    Relation r = { .kind = kind, .a = *a, .b = b ? *b : *a, .value = NAN };
    double one_ = 0, two = 0;
    bool same_ = b && b->kind == a->kind && b->id == a->id, line = b && line_of(c, a, &one_) && line_of(c, b, &two);
    if (!b || (same_ && b->part == a->part)) {
        if (kind != REL_DISTANCE || !relation_ends(c, p->aspect, a, &r.a, &r.b)) return false;
    } else if (same_ && a->kind == END_LAYER && line) {         /* two sides of a layer, one in front of the other: what is between them */
        End side = *a;
        if (kind != REL_DISTANCE || fabs(remainder(one_ - two, 180)) > 1e-6) return false;
        side.part = 1 + (a->part - 1 == SPOT_LEFT || a->part - 1 == SPOT_RIGHT ? SPOT_TOP : SPOT_LEFT);
        if (!relation_ends(c, p->aspect, &side, &r.a, &r.b)) return false;
    }
    if (!relation_tidy(c, p->aspect, &r) || (r.kind != kind && kind != REL_DISTANCE)) return false;
    if (r.kind == REL_ANGLE) {
        /* the one of the four where the pointer is */
        float x, y;
        double begins, best = 1e300;
        for (int i = 0; i < 2; i++) {
            Relation t = r;
            t.inside = i;
            t.value = NAN;
            if (!relation_tidy(c, p->aspect, &t) || !corner_of(p, c, &t, &x, &y, &begins)) continue;
            double off = fabs(remainder(pointer_angle(x, y, in.x, in.y) - begins - t.value / 2, 180)) - t.value / 2;
            if (off < best) { best = off; r = t; }
        }
    } else if (r.kind == REL_DISTANCE && is_point(c, &r.a) && is_point(c, &r.b)) {
        Aim m, n;
        if (aims_find(c, p->aspect, &r.a, &m) && aims_find(c, p->aspect, &r.b, &n)) {
            double x = view_back_x(in.x, in.y), y = view_back_y(in.x, in.y), thin = .01;
            bool level = x > fmin(m.x, n.x) && x < fmax(m.x, n.x), upright = y > fmin(m.y, n.y) && y < fmax(m.y, n.y), flat = fabs(m.x - n.x) < thin || fabs(m.y - n.y) < thin;
            r.along = flat || level == upright ? ALONG_LINE : level ? ALONG_X : ALONG_Y;
        }
        if (ties.way == TIE_X) r.along = ALONG_X;
        if (ties.way == TIE_Y) r.along = ALONG_Y;
        if (ties.way == TIE_STRAIGHT) r.along = ALONG_LINE;
        r.value = NAN;
        if (!relation_tidy(c, p->aspect, &r)) return false;
    }
    r.away = away_at(p, c, &r, in.x, in.y);
    *out = r;
    return true;
}

/* ---- on the canvas ---- */

static u32 dragging;            /* its number goes with the mouse */
static bool far_;
static float from_x, from_y, grip_x, grip_y;

bool ties_mouse(const Project *p, const Canvas *c, bool free)
{
    (void)p;
    if (writing && !find(c, writing)) writing = 0;
    if (waiting[0] && !writing) {
        const Relation *there_ = find(c, waiting[0]);
        if (in.text[0] && !ui_focus()) { size_t n = strlen(typed); snprintf(typed + n, sizeof typed - n, "%s", in.text); in.text[0] = 0; }
        if (typed[0] && ui_key_hit(VK_RETURN)) accepted = true;
        if (there_ && accepted) { ties_write(p, there_, typed); waiting[0] = waiting[1] = 0; typed[0] = 0; ui_dirty_all(); }
        else if (there_) { ties.chosen = waiting[0]; waiting[0] = waiting[1]; waiting[1] = 0; ties_edit(); }
        else if (clock_now() - asked > 3) waiting[0] = waiting[1] = 0;          /* it could not be */
        else ui_wake_after(.03);
    }
    if (dragging) {
        const Relation *r = find(c, dragging);
        if (!in.down[MOUSE_LEFT] || !r) dragging = 0;
        else {
            ui_act(ui_id("tie", (int)dragging), (Rect){ 0 });
            far_ |= hypotf(in.x - from_x, in.y - from_y) > dp(3);
            double v = far_ ? away_at(p, c, r, in.x - grip_x, in.y - grip_y) : r->away;
            if (v != r->away) edit_do((Edit){ .kind = EDIT_RELATION_PLACE, .a = (int)r->id, .v = v, .gesture = ui_gesture() });
            ui_set_cursor(CURSOR_MOVE);
            return true;
        }
    }
    if (!free || ties.placing || !ui_over(view_now.box)) return false;
    for (int i = labels.n - 1; i >= 0; i--) {
        const Label *l = &labels.v[i];
        if (l->id == writing && ui_over(l->r)) return true;             /* the field takes it when it is drawn */
        const Relation *r = find(c, l->id);
        if (!r || !ui_over(l->r)) continue;
        char a[80], b[80], tip[200];
        Act act = ui_act(ui_id("tie", (int)l->id), l->r);
        snprintf(tip, sizeof tip, "%s, %s", ties_name(c, &r->a, a, sizeof a), ties_name(c, &r->b, b, sizeof b));
        ui_set_cursor(CURSOR_HAND);
        ui_tip(ui_id("tie", (int)l->id), l->r, tip);
        if (act.pressed || act.menu) { ties.chosen = l->id; ui_dirty_all(); }
        if (act.pressed && act.twice && l->number) ties_edit();
        else if (act.pressed && l->number) {
            dragging = l->id;
            far_ = false;
            from_x = in.x; from_y = in.y;
            grip_x = in.x - (l->r.x0 + l->r.x1) / 2; grip_y = in.y - (l->r.y0 + l->r.y1) / 2;
        }
        if (act.menu) command_menu("relation", (Rect){ in.x, in.y, in.x, in.y });
        return true;
    }
    return false;
}

/* Something beside the last ones, so that they do not cover each other. */
static Rect room(Rect r, float dx, float dy)
{
    for (int turn = 0; turn < 12; turn++) {
        bool on = false;
        for (int i = 0; i < labels.n; i++) on |= !rect_empty(rect_and(labels.v[i].r, r));
        if (!on) break;
        r = (Rect){ r.x0 + dx, r.y0 + dy, r.x1 + dx, r.y1 + dy };
    }
    return r;
}

static void arrow(float x, float y, float ux, float uy, u32 color)
{
    float s = dp(6), t = dp(2.5f);
    draw_line(x, y, x + ux * s - uy * t, y + uy * s + ux * t, 1.2f, color);
    draw_line(x, y, x + ux * s + uy * t, y + uy * s - ux * t, 1.2f, color);
}

static void label(const Project *p, const Canvas *c, const Relation *r, float x, float y, float dx, float dy, u32 color)
{
    char s[64] = "";
    bool number_ = r->kind == REL_DISTANCE || r->kind == REL_ANGLE, write = r->id && writing == r->id;
    if (number_) ties_text(p, r, s, sizeof s);
    float w = write ? dp(96) : number_ ? text_dp(FONT_REGULAR, TEXT_SMALL, s) + dp(12) : dp(20), h = dp(20);
    const Rect v = rect_inset(view_now.box, dp(4));
    Rect box = rect(floorf(fclamp(x - w / 2, v.x0, fmax2(v.x0, v.x1 - w))), floorf(fclamp(y - h / 2, v.y0, fmax2(v.y0, v.y1 - h))), w, h);
    if (!write) box = room(box, dx, dy);
    vec_push(&labels, ((Label){ r->id, box, number_ }));
    if (write) {
        u32 id = ui_id("write", 0);
        char now[256];
        ties_written(p, r, now, sizeof now);
        if (begin_writing) {
            text_field_begin(id, now);
            if (typed[0]) str_copy(in.text, sizeof in.text, typed);
            typed[0] = 0;
            begin_writing = false;
        }
        char was[256];
        str_copy(was, sizeof was, now);
        if (text_field(id, box, now, sizeof now, ALIGN_CENTER) && strcmp(now, was)) ties_write(p, r, now);
        if (!text_field_open(id)) writing = 0;
        return;
    }
    bool on = !r->id || ties.chosen == r->id;
    draw_rect(box, dp(3), ui_over(box) ? theme.hover : theme.popup);
    if (number_) draw_text(box, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, on ? theme.accent : color == theme.danger ? color : theme.text, s);
    else draw_icon(box, ties_icon(c, r), 14, on ? theme.accent : color);
}

static void one(const Project *p, const Canvas *c, const Relation *r, int turn)
{
    double at[2][2];
    if (!relation_place(c, p->aspect, r, at)) return;
    const Rect v = view_now.box;
    float x0 = view_x(at[0][0], at[0][1]), y0 = view_y(at[0][0], at[0][1]), x1 = view_x(at[1][0], at[1][1]), y1 = view_y(at[1][0], at[1][1]), step = dp(26);
    float mx = (v.x0 + v.x1) / 2, my = (v.y0 + v.y1) / 2;
    u32 color = r->id && ties_blamed(r->id) ? theme.danger : !r->id || ties.chosen == r->id ? theme.accent : 0xFF9FB8C4u;
    const Guide *a = guide_of(c, &r->a), *b = guide_of(c, &r->b);
    double angle_a = 0, angle_b = 0;
    bool line_a = line_of(c, &r->a, &angle_a), line_b = line_of(c, &r->b, &angle_b), number_ = r->kind == REL_DISTANCE || r->kind == REL_ANGLE;
    /* those without a number are many: only what they tie shows them */
    if (!number_ && !ties.relating && ties.chosen != r->id && !ties_blamed(r->id) && !ties_picked(r->a.kind, r->a.id) && !ties_picked(r->b.kind, r->b.id)) return;
    if ((a && guide_unseen(a)) || (b && guide_unseen(b))) return;
    if (r->kind == REL_ANGLE) {
        double from = (r->inside ? angle_b : angle_a) - view_now.angle + (r->away < 0 ? 180 : 0);        /* as it is seen */
        float radius = r->away ? fmax2(dp(ARC_LEAST), (float)fabs(r->away) * view_now.zoom) : dp(34);
        if (r->away) for (int i = 0; i < 2; i++) {              /* the lines may not come so far */
            double t = (from + (i ? r->value : 0)) * DEG;
            draw_line(x0, y0, x0 + (float)cos(t) * (radius + dp(4)), y0 - (float)sin(t) * (radius + dp(4)), 1, color_alpha(color, .5f));
        }
        if (rect_has(v, x0, y0) || r->away) draw_arc(x0, y0, radius, dp(1.5f), (float)(fmod(450 + 1080 - from - r->value, 360) * DEG), (float)(r->value * DEG), color);
        double mid = (from + r->value / 2) * DEG;
        label(p, c, r, x0 + (float)cos(mid) * (radius + dp(28)), y0 - (float)sin(mid) * (radius + dp(18)), 0, step, color);
        return;
    }
    if (r->kind != REL_DISTANCE) {
        if (r->kind == REL_PARALLEL && line_a && line_b) {              /* between the two, where they are in view */
            float len = hypotf(x1 - x0, y1 - y0), nx = 0, ny = 1;
            if (len > .5f) { nx = -(y1 - y0) / len; ny = (x1 - x0) / len; }
            float s = (mx - (x0 + x1) / 2) * nx + (my - (y0 + y1) / 2) * ny;
            label(p, c, r, (x0 + x1) / 2 + s * nx, (y0 + y1) / 2 + s * ny, nx * step, ny * step, color);
        } else label(p, c, r, (x0 + x1) / 2 + dp(16), (y0 + y1) / 2 - dp(16), dp(22), 0, color);
        return;
    }
    Span at_;
    if (!span_of(p, c, r, &at_)) return;
    float len = at_.len, ux = at_.ux, uy = at_.uy, nx = at_.nx, ny = at_.ny, cx = at_.cx, cy = at_.cy, middle = (mx - cx) * nx + (my - cy) * ny;
    float s = dp(22) + dp(24) * (float)(turn % 3);
    if (r->away) s = (float)r->away * view_now.zoom;
    else     if (line_a && line_b) s = middle + (float)(turn % 5 - 2) * step;
    else if (!rect_has(rect_inset(v, dp(12)), cx + nx * s, cy + ny * s)) {
        s = -s;                         /* on the other side; and if it is not seen there either, in the middle of the view */
        if (!rect_has(rect_inset(v, dp(12)), cx + nx * s, cy + ny * s)) s = middle;
    }
    u32 faint = color_alpha(color, .5f);
    Aim m;          /* from the point itself, that is not beside the other one when only sideways is measured */
    float px = x1, py = y1;
    if (r->along && aims_find(c, p->aspect, &r->b, &m)) { px = view_x(m.x, m.y); py = view_y(m.x, m.y); }
    if (!line_a || r->away) draw_line(x0, y0, x0 + nx * s, y0 + ny * s, 1, faint);
    if (!line_b || r->away) draw_line(px, py, x1 + nx * s, y1 + ny * s, 1, faint);
    float ax = x0 + nx * s, ay = y0 + ny * s, bx = x1 + nx * s, by = y1 + ny * s;
    draw_line(ax, ay, bx, by, 1.2f, color);
    if (len > dp(16)) { arrow(ax, ay, ux, uy, color); arrow(bx, by, -ux, -uy, color); }
    label(p, c, r, (ax + bx) / 2, (ay + by) / 2, nx * step * (s < 0 ? -1 : 1), ny * step * (s < 0 ? -1 : 1), color);
}

void ties_draw(const Project *p, const Canvas *c, bool shown)
{
    labels.n = 0;
    if (!assist.ties || (!shown && !writing)) return;
    for (int i = 0; i < c->relation.n; i++) one(p, c, &c->relation.v[i], i);
}

void ties_preview(const Project *p, const Canvas *c, const Relation *r) { one(p, c, r, 0); }