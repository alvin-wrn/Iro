/* How things that are tied to each other move.

   Each relation gives one or two numbers that have to be zero, and each thing that can move
   has a few that can change. Newton's method finds the smallest change that makes them all
   zero. First what was moved by hand stays where it was put and nothing turns; only when that
   is not possible lines may turn, then those with two ends become longer or shorter, then layers
   turn, and at last what was put there gives way. A line whose end is joined to something is its
   two ends from the beginning: so the sides of a rectangle grow instead of going away with it. */
#include "doc/document.h"
#include "doc/refs.h"
#include "doc/relation.h"

#define RAD (3.14159265358979323846 / 180)
#define LEVER 500.          /* pixels that weigh the same as turning one radian */
#define GOOD 1e-6
#define STEPS 40

const char *const spot_ids[SPOTS] = { "origin", "top", "top right", "left", "center", "right", "bottom left", "bottom", "bottom right", "left side", "top side", "right side", "bottom side", "vertical middle", "horizontal middle", "diagonal down", "diagonal up" };
const char *const relation_ids[REL_KINDS] = { "distance", "angle", "parallel", "perpendicular", "tangent", "coincident", "equal" };

/* With y upwards, and as wide as high. A curve is its first point, except for what touches it. */
typedef enum { GEO_NONE, GEO_POINT, GEO_LINE, GEO_CIRCLE, GEO_CURVE } GeoKind;
typedef struct { GeoKind kind; double x, y, angle, r, length; const Guide *g; } Geo;

/* One thing that moves. */
typedef struct {
    EndKind kind;
    u32 id;
    double x, y;                        /* what it turns around */
    double move[4];                     /* right, up, and to the left in radians times LEVER; or how far each end goes, right and up */
    int guide;                          /* with two ends: which one it is, or -1 */
    bool fixed, held, joined;           /* joined: one of its ends is */
    bool bends;                         /* now it is its two ends */
} Body;

typedef struct {
    const Canvas *c, *was;
    double aspect;
    Body *body;
    int bodies;
    double *turned;                     /* of each guide: how many degrees more than the file says, so that lines do not turn over */
} Knot;

typedef struct { const Relation *r; double side; int a, b; bool flat; } Tie;

/* ---- what things are ---- */

u32 relation_root(const Canvas *c, u32 layer)
{
    for (int turns = 0; turns <= c->layer.n; turns++) {
        int i = canvas_find_layer(c, layer);
        if (i < 0) return 0;
        const Layer *l = &c->layer.v[i];
        u32 up = l->follow ? l->follow : l->live.of && !l->live.axis ? l->live.of : 0;
        if (!up || canvas_find_layer(c, up) < 0) return layer;
        layer = up;
    }
    return layer;
}

void relation_spot(const Canvas *c, int spot, double *x, double *y)
{
    RefFrame f;
    double angle;
    refs_canvas(c, &f);
    refs_place(&f, 1, spot, x, y, &angle);
}

static Geo guide_geo(const Guide *g, double aspect)
{
    static const GeoKind kinds[GUIDE_SHAPES] = { GEO_LINE, GEO_CIRCLE, GEO_CURVE };
    return (Geo){ kinds[g->shape], g->x * aspect, -g->y, g->shape == GUIDE_LINE ? g->angle * RAD : 0, g->radius, g->length, g };
}

static Geo end_geo(const Canvas *c, double aspect, const End *e)
{
    double x, y, angle;
    if (e->kind == END_ORIGIN) return (Geo){ .kind = GEO_POINT };
    if (e->kind == END_LAYER || e->kind == END_KINDS) {
        bool line = e->kind == END_LAYER && e->part > SPOT_LEFT;
        if (e->kind == END_LAYER && (e->part < 0 || e->part > SPOTS || canvas_find_layer(c, e->id) < 0)) return (Geo){ 0 };
        return (Geo){ .kind = line ? GEO_LINE : GEO_POINT, .x = e->x * aspect, .y = -e->y, .angle = line ? e->angle * RAD : 0 };
    }
    if (e->kind == END_CANVAS) {
        if (e->part < 0 || e->part >= SPOTS) return (Geo){ 0 };
        RefFrame f;
        refs_canvas(c, &f);
        refs_place(&f, aspect, e->part, &x, &y, &angle);
        return (Geo){ .kind = refs_is_line(e->part) ? GEO_LINE : GEO_POINT, .x = x * aspect, .y = -y, .angle = angle * RAD };
    }
    int i = canvas_find_guide(c, e->id);
    if (i < 0) return (Geo){ 0 };
    if (!e->part) return guide_geo(&c->guide.v[i], aspect);
    return guide_key(&c->guide.v[i], aspect, e->part, &x, &y) ? (Geo){ .kind = GEO_POINT, .x = x * aspect, .y = -y } : (Geo){ 0 };
}

/* The horizontal through the origin, for what needs a direction. */
static void as_line(const Relation *r, Geo *a, Geo *b)
{
    if (r->kind == REL_DISTANCE || r->kind == REL_TANGENT || r->kind >= REL_JOIN) return;
    if ((r->a.kind == END_ORIGIN || r->a.kind == END_CANVAS) && b->kind == GEO_LINE) a->kind = GEO_LINE;
    if ((r->b.kind == END_ORIGIN || r->b.kind == END_CANVAS) && a->kind == GEO_LINE) b->kind = GEO_LINE;
}

static double fold(double a)            /* the same direction, from -90 to 90 */
{
    a = fmod(a, 180 * RAD);
    return a > 90 * RAD ? a - 180 * RAD : a <= -90 * RAD ? a + 180 * RAD : a;
}

static double off_line(const Geo *l, const Geo *p) { return (p->y - l->y) * cos(l->angle) - (p->x - l->x) * sin(l->angle); }

/* How far a line or a circle is from only touching the curve: a line has all of it on that side. */
static double touch(const Geo *c, const Geo *to, double side, double aspect, double at[2])
{
    double co = cos(c->angle), si = sin(c->angle), x0 = c->g->x * aspect, y0 = -c->g->y;
    if (to->kind == GEO_CIRCLE) {
        double x = to->x - c->x, y = to->y - c->y, px, py;
        double d = guide_closest(c->g, aspect, (x0 + co * x + si * y) / aspect, -(y0 - si * x + co * y), &px, &py);
        x = px * aspect - x0;
        y = -py - y0;
        at[0] = c->x + co * x - si * y;
        at[1] = c->y + si * x + co * y;
        return d - to->r;
    }
    double best = 1e300;
    for (int i = c->g->curve->pieces - 1; i >= 0; i--) {
        double (*from)[2] = c->g->curve->cubic[i];
        Cubic q;
        double e[4], t[4] = { 0, 1 };
        int n = 2;
        for (int k = 0; k < 4; k++) {
            double x = from[k][0] * aspect - x0, y = -from[k][1] - y0;
            Geo p = { .x = c->x + co * x - si * y, .y = c->y + si * x + co * y };
            q[k][0] = p.x;
            q[k][1] = p.y;
            e[k] = side * off_line(to, &p);
        }
        /* where it stops coming nearer */
        double a = e[3] - 3 * e[2] + 3 * e[1] - e[0], b = 2 * (e[2] - 2 * e[1] + e[0]), f = e[1] - e[0], root = b * b - 4 * a * f;
        if (root >= 0) {
            double w = -(b + (b < 0 ? -sqrt(root) : sqrt(root))) / 2;
            if (fabs(a) > 1e-12) t[n++] = w / a;
            if (fabs(w) > 1e-12) t[n++] = f / w;
        }
        for (int k = 0; k < n; k++) {
            double o[2];
            if (!(t[k] >= 0 && t[k] <= 1)) continue;
            cubic_at(q, t[k], o);
            double d = side * off_line(to, &(Geo){ .x = o[0], .y = o[1] });
            if (d < best) { best = d; at[0] = o[0]; at[1] = o[1]; }
        }
    }
    return best;
}

/* From a to b, with its sign. */
static double distance(const Relation *r, const Geo *a, const Geo *b, bool flat)
{
    if (a->kind == GEO_LINE) return off_line(a, b);
    if (b->kind == GEO_LINE) return off_line(b, a);
    if (r->along == ALONG_X) return b->x - a->x;
    if (r->along == ALONG_Y) return a->y - b->y;
    return flat ? b->x - a->x : hypot(b->x - a->x, b->y - a->y);
}

/* Going sideways it is counted in columns, which may not be as wide as rows are high. */
static double columns(const Relation *r, const Geo *a, const Geo *b, double aspect)
{
    const Geo *l = a->kind == GEO_LINE ? a : b->kind == GEO_LINE ? b : NULL;
    return l ? fabs(cos(l->angle)) < 1e-9 ? aspect : 1 : r->along == ALONG_X ? aspect : 1;
}

/* How far it is from being true. Returns how many numbers that is. */
static int rows(const Relation *r, Geo a, Geo b, double side, bool flat, double aspect, double out[2])
{
    as_line(r, &a, &b);
    bool lines = a.kind == GEO_LINE && b.kind == GEO_LINE, circles = a.kind == GEO_CIRCLE && b.kind == GEO_CIRCLE;
    double off = a.kind == GEO_LINE ? off_line(&a, &b) : b.kind == GEO_LINE ? off_line(&b, &a) : flat ? b.x - a.x : hypot(b.x - a.x, b.y - a.y);
    switch (r->kind) {
    case REL_DISTANCE:
        out[0] = distance(r, &a, &b, flat) - side * r->value * columns(r, &a, &b, aspect);
        if (!lines) return 1;
        out[1] = fold(b.angle - a.angle) * LEVER;
        return 2;
    case REL_ANGLE: out[0] = fold(r->inside ? a.angle - b.angle - r->value * RAD : b.angle - a.angle - r->value * RAD) * LEVER; return 1;
    case REL_PARALLEL:
        if (circles) { out[0] = b.x - a.x; out[1] = b.y - a.y; return 2; }
        out[0] = fold(b.angle - a.angle) * LEVER;
        return 1;
    case REL_JOIN:
        if (a.kind == GEO_CURVE || b.kind == GEO_CURVE) { double at[2]; out[0] = touch(a.kind == GEO_CURVE ? &a : &b, &(Geo){ .kind = GEO_CIRCLE, .x = a.kind == GEO_CURVE ? b.x : a.x, .y = a.kind == GEO_CURVE ? b.y : a.y }, 1, aspect, at); return 1; }
        if (lines) { out[0] = off_line(&a, &b); out[1] = fold(b.angle - a.angle) * LEVER; return 2; }
        if (a.kind == GEO_LINE || b.kind == GEO_LINE) { out[0] = off; return 1; }
        if (a.kind != b.kind) { out[0] = off - a.r - b.r; return 1; }
        out[0] = r->along == ALONG_Y ? b.y - a.y : b.x - a.x;
        out[1] = b.y - a.y;
        return r->along ? 1 : 2;
    case REL_EQUAL: out[0] = b.length - a.length; return 1;
    case REL_SQUARE: out[0] = lines ? fold(b.angle - a.angle - 90 * RAD) * LEVER : circles ? off - hypot(a.r, b.r) : off; return 1;
    default:
        if (a.kind == GEO_CURVE || b.kind == GEO_CURVE) { double at[2]; out[0] = touch(a.kind == GEO_CURVE ? &a : &b, a.kind == GEO_CURVE ? &b : &a, side, aspect, at); return 1; }
        out[0] = off - (circles ? r->inside ? fabs(a.r - b.r) : a.r + b.r : side * (a.r + b.r));
        return 1;
    }
}

static bool makes_sense(const Relation *r, Geo a, Geo b)
{
    bool still_a = r->a.kind == END_ORIGIN || r->a.kind == END_CANVAS, still_b = r->b.kind == END_ORIGIN || r->b.kind == END_CANVAS;
    if (!a.kind || !b.kind || (still_a && still_b)) return false;
    /* of the same layer, how big it is; of the same guide, only how long */
    if (relation_sizes(r)) return r->kind == REL_DISTANCE && r->a.part != r->b.part && r->a.part >= 1 && r->b.part >= 1 && r->a.part <= SPOT_LEFT && r->b.part <= SPOT_LEFT;
    if (r->a.kind == r->b.kind && r->a.id == r->b.id) return r->a.kind == END_GUIDE && r->kind == REL_DISTANCE && r->a.part && r->b.part && r->a.part != r->b.part && r->a.part <= KEY_END && r->b.part <= KEY_END;
    if (r->kind == REL_EQUAL) return a.kind == GEO_LINE && b.kind == GEO_LINE && a.length > 0 && b.length > 0;
    if (a.kind == GEO_CURVE || b.kind == GEO_CURVE) {
        GeoKind other = a.kind == GEO_CURVE ? b.kind : a.kind;
        return r->kind == REL_DISTANCE || (r->kind == REL_JOIN && other == GEO_POINT) || (r->kind == REL_TANGENT && (other == GEO_LINE || other == GEO_CIRCLE));
    }
    as_line(r, &a, &b);
    bool lines = a.kind == GEO_LINE && b.kind == GEO_LINE, circles = a.kind == GEO_CIRCLE && b.kind == GEO_CIRCLE;
    bool both = (a.kind == GEO_LINE && b.kind == GEO_CIRCLE) || (a.kind == GEO_CIRCLE && b.kind == GEO_LINE);
    return r->kind == REL_DISTANCE || r->kind == REL_JOIN || (r->kind == REL_ANGLE ? lines : r->kind == REL_PARALLEL ? lines || circles : r->kind == REL_SQUARE ? lines || circles || both : circles || both);
}

bool relation_measure(const Canvas *c, double aspect, const Relation *r, double *value)
{
    Geo a = end_geo(c, aspect, &r->a), b = end_geo(c, aspect, &r->b);
    if (!makes_sense(r, a, b)) return false;
    double v = r->value;
    if (r->kind == REL_DISTANCE) v = fabs(distance(r, &a, &b, false)) / columns(r, &a, &b, aspect);
    if (r->kind == REL_ANGLE) { v = fold(r->inside ? a.angle - b.angle : b.angle - a.angle) / RAD; if (v < 0) v += 180; }
    *value = floor(v * 1e6 + .5) / 1e6;
    return true;
}

bool relation_tidy(const Canvas *c, double aspect, Relation *r)
{
    if ((int)r->kind < 0 || r->kind >= REL_KINDS || (int)r->along < 0 || r->along >= ALONG_KINDS || (int)r->a.kind < 0 || r->a.kind >= END_KINDS || (int)r->b.kind < 0 || r->b.kind >= END_KINDS) return false;
    if (!isfinite(r->a.x + r->a.y + r->b.x + r->b.y)) return false;
    Geo a = end_geo(c, aspect, &r->a), b = end_geo(c, aspect, &r->b);
    if (r->kind == REL_DISTANCE && a.kind == GEO_LINE && b.kind == GEO_LINE && fabs(fold(b.angle - a.angle)) > .01 * RAD) { r->kind = REL_ANGLE; r->value = NAN; }
    if (!makes_sense(r, a, b)) return false;
    if (a.kind == GEO_LINE || b.kind == GEO_LINE || r->kind != REL_DISTANCE) r->along = ALONG_LINE;
    double d = hypot(b.x - a.x, b.y - a.y);
    if (r->kind == REL_TANGENT) r->inside = a.kind == b.kind && fabs(d - fabs(a.r - b.r)) < fabs(d - a.r - b.r);
    if (r->kind != REL_DISTANCE && r->kind != REL_ANGLE) r->value = 0;
    else if (!isfinite(r->value) && !relation_measure(c, aspect, r, &r->value)) return false;
    return fabs(r->value) <= 1e6;
}

static bool end_same(const End *a, const End *b) { return a->kind == b->kind && a->id == b->id && a->part == b->part && (a->kind != END_LAYER || a->part || (a->x == b->x && a->y == b->y)); }

bool relation_same(const Relation *a, const Relation *b)
{
    return a->kind == b->kind && a->along == b->along && ((end_same(&a->a, &b->a) && end_same(&a->b, &b->b)) || (end_same(&a->a, &b->b) && end_same(&a->b, &b->a)));
}

bool relation_place(const Canvas *c, double aspect, const Relation *r, double at[2][2])
{
    Geo a = end_geo(c, aspect, &r->a), b = end_geo(c, aspect, &r->b);
    if (!makes_sense(r, a, b)) return false;
    as_line(r, &a, &b);
    for (int q = 0; q < 2; q++) {       /* one with ends is seen in its middle */
        Geo *g = q ? &b : &a;
        if (g->kind == GEO_LINE && g->length) { g->x += cos(g->angle) * g->length / 2; g->y += sin(g->angle) * g->length / 2; }
    }
    if (r->kind == REL_EQUAL) { at[0][0] = a.x / aspect; at[0][1] = -a.y; at[1][0] = b.x / aspect; at[1][1] = -b.y; return true; }
    if (r->kind == REL_JOIN && (a.kind == GEO_CURVE || b.kind == GEO_CURVE)) { if (a.kind == GEO_CURVE) a = b; else b = a; }
    if (r->kind == REL_TANGENT && (a.kind == GEO_CURVE || b.kind == GEO_CURVE)) {
        Geo *q = a.kind == GEO_CURVE ? &a : &b, *to = q == &a ? &b : &a;
        double p[2];
        touch(q, to, to->kind == GEO_LINE && off_line(to, q) < 0 ? -1 : 1, aspect, p);
        a.x = b.x = p[0];
        a.y = b.y = p[1];
    } else if (a.kind == GEO_LINE && b.kind == GEO_LINE && fabs(sin(b.angle - a.angle)) > 1e-6) {
        /* where they cross */
        double t = ((b.x - a.x) * sin(b.angle) - (b.y - a.y) * cos(b.angle)) / sin(b.angle - a.angle);
        a.x += t * cos(a.angle);
        a.y += t * sin(a.angle);
        b = a;
    } else if (a.kind == GEO_LINE || b.kind == GEO_LINE) {
        /* from the point, or the middle of the circle, to the line */
        Geo *l = a.kind == GEO_LINE ? &a : &b, *p = l == &a ? &b : &a;
        double d = off_line(l, p);
        l->x = p->x + d * sin(l->angle);
        l->y = p->y - d * cos(l->angle);
        if (r->kind != REL_DISTANCE) *p = *l;
    } else if (r->kind == REL_DISTANCE) {
        if (r->along == ALONG_X) b.y = a.y;
        if (r->along == ALONG_Y) b.x = a.x;
    } else if (r->kind != REL_PARALLEL) {
        double d = hypot(b.x - a.x, b.y - a.y), k = d > 0 ? a.r / d : 0;
        if (r->inside && b.r > a.r) k = -k;
        a.x += (b.x - a.x) * k;
        a.y += (b.y - a.y) * k;
        b = a;
    }
    at[0][0] = a.x / aspect; at[0][1] = -a.y;
    at[1][0] = b.x / aspect; at[1][1] = -b.y;
    return true;
}

bool relation_ends(const Canvas *c, double aspect, const End *line, End *a, End *b)
{
    static const int corner[SPOTS - SPOT_LEFT][2] = { { 0, 6 }, { 0, 2 }, { 2, 8 }, { 6, 8 }, { 1, 7 }, { 3, 5 }, { 0, 8 }, { 6, 2 } };
    *a = *b = *line;
    if (line->kind == END_GUIDE) {
        int i = canvas_find_guide(c, line->id);
        a->part = KEY_START;
        b->part = KEY_END;
        return i >= 0 && !line->part && c->guide.v[i].shape == GUIDE_LINE && c->guide.v[i].length > 0;
    }
    if (line->kind != END_LAYER || line->part <= SPOT_LEFT || line->part > SPOTS) return false;
    int l = canvas_find_layer(c, line->id);
    RefFrame f;
    if (l < 0 || !refs_known(c, &c->layer.v[l], &f)) return false;
    a->part = 1 + corner[line->part - 1 - SPOT_LEFT][0];
    b->part = 1 + corner[line->part - 1 - SPOT_LEFT][1];
    refs_place(&f, aspect, a->part - 1, &a->x, &a->y, &a->angle);
    refs_place(&f, aspect, b->part - 1, &b->x, &b->y, &b->angle);
    return true;
}

const Relation *relation_length(const Canvas *c, u32 guide)
{
    for (int i = 0; i < c->relation.n; i++) {
        const Relation *r = &c->relation.v[i];
        if (r->kind == REL_DISTANCE && !r->along && r->a.kind == END_GUIDE && r->b.kind == END_GUIDE && r->a.id == guide && r->b.id == guide) return r;
    }
    return NULL;
}

/* ---- things that move ---- */

static int body_of(const Knot *k, const End *e)
{
    EndKind kind = e->kind;
    u32 id = e->id;
    if (kind != END_GUIDE && kind != END_LAYER) return -1;
    if (kind == END_GUIDE) {
        int i = canvas_find_guide(k->c, id);
        if (i < 0) return -1;
        if (k->c->guide.v[i].layer && canvas_find_layer(k->c, k->c->guide.v[i].layer) >= 0) { kind = END_LAYER; id = k->c->guide.v[i].layer; }
    }
    if (kind == END_LAYER) id = relation_root(k->c, id);
    for (int i = 0; i < k->bodies; i++) if (k->body[i].kind == kind && k->body[i].id == id) return i;
    return -1;
}

static void add_body(Knot *k, const End *e)
{
    if ((e->kind != END_GUIDE && e->kind != END_LAYER) || body_of(k, e) >= 0) return;
    const Canvas *c = k->c;
    Body b = { .kind = e->kind, .id = e->id, .guide = -1 };
    Geo g = end_geo(c, k->aspect, e);
    if (!g.kind) return;
    if (b.kind == END_GUIDE) {
        u32 l = c->guide.v[canvas_find_guide(c, b.id)].layer;
        if (l && canvas_find_layer(c, l) >= 0) { b.kind = END_LAYER; b.id = l; }
        else {
            int i = canvas_find_guide(c, b.id);
            b.fixed = guide_still(&c->guide.v[i]);
            if (c->guide.v[i].shape == GUIDE_LINE && c->guide.v[i].length) b.guide = i;
        }
    }
    if (b.kind == END_LAYER) {
        b.id = relation_root(c, b.id);
        const Layer *l = &c->layer.v[canvas_find_layer(c, b.id)];
        b.fixed = layer_still(l) || (l->live.of && l->live.axis);
    }
    b.x = g.x;
    b.y = g.y;
    k->body[k->bodies++] = b;
}

/* Where its two ends are now: x, y, x, y. */
static void both_ends(const Knot *k, const Body *b, double at[4])
{
    Geo g = guide_geo(&k->c->guide.v[b->guide], k->aspect);
    at[0] = g.x + b->move[0];
    at[1] = g.y + b->move[1];
    at[2] = g.x + cos(g.angle) * g.length + b->move[2];
    at[3] = g.y + sin(g.angle) * g.length + b->move[3];
}

static Geo bent(const Knot *k, const End *e, const Body *b)
{
    double v[4];
    both_ends(k, b, v);
    if (e->part == KEY_START) return (Geo){ .kind = GEO_POINT, .x = v[0], .y = v[1] };
    if (e->part == KEY_END) return (Geo){ .kind = GEO_POINT, .x = v[2], .y = v[3] };
    if (e->part) return (Geo){ .kind = GEO_POINT, .x = (v[0] + v[2]) / 2, .y = (v[1] + v[3]) / 2 };
    const Guide *g = &k->c->guide.v[b->guide];
    double turn = remainder(atan2(v[3] - v[1], v[2] - v[0]) - g->angle * RAD, 360 * RAD);
    return (Geo){ GEO_LINE, v[0], v[1], (g->angle + k->turned[b->guide]) * RAD + turn, 0, hypot(v[2] - v[0], v[3] - v[1]), g };
}

static Geo moved(const Knot *k, const End *e, int body)
{
    if (body >= 0 && k->body[body].bends) return bent(k, e, &k->body[body]);
    Geo g = end_geo(k->c, k->aspect, e);
    if (e->kind == END_GUIDE && !e->part) g.angle += k->turned[canvas_find_guide(k->c, e->id)] * RAD;
    if (body < 0) return g;
    const Body *b = &k->body[body];
    double t = b->move[2] / LEVER, co = cos(t), si = sin(t), x = g.x - b->x, y = g.y - b->y;
    g.x = b->x + b->move[0] + (t ? co * x - si * y : x);
    g.y = b->y + b->move[1] + (t ? si * x + co * y : y);
    g.angle += t;
    return g;
}

static int look(const Knot *k, const Tie *t, double out[2]) { return rows(t->r, moved(k, &t->r->a, t->a), moved(k, &t->r->b, t->b), t->side, t->flat, k->aspect, out); }

static double worst(const Knot *k, const Tie *t, int n)
{
    double w = 0, e[2];
    for (int i = 0; i < n; i++) for (int q = look(k, &t[i], e) - 1; q >= 0; q--) w = isfinite(e[q]) ? fmax(w, fabs(e[q])) : 1e300;
    return w;
}

/* How easily each part moves; 0: not at all. turns: 0, nothing does; 1, lines; 2, and they are as long as needed; 3, and layers. */
static double ease(const Knot *k, const Body *b, int part, int turns, bool light)
{
    if (b->fixed || (b->held && !light)) return 0;
    double e = b->held ? 1e-6 : 1;
    if (b->bends) return e;
    if (part > 2) return 0;
    if (part < 2) return e;
    if (b->kind == END_GUIDE) return turns > 0 && k->c->guide.v[canvas_find_guide(k->c, b->id)].shape == GUIDE_LINE ? e * 1e-5 : 0;
    return turns > 2 ? e * 1e-6 : 0;
}

/* A x = b, with A symmetric. */
static void solve(double *a, double *x, int n)
{
    double most = 0;
    for (int i = 0; i < n; i++) most = fmax(most, a[i * n + i]);
    for (int i = 0; i < n; i++) a[i * n + i] += a[i * n + i] * 1e-10 + most * 1e-17 + 1e-300;
    for (int i = 0; i < n; i++)
        for (int j = 0; j <= i; j++) {
            double s = a[i * n + j];
            for (int q = 0; q < j; q++) s -= a[i * n + q] * a[j * n + q];
            if (i == j) a[i * n + i] = s > 1e-13 * a[i * n + i] ? sqrt(s) : 1e150;      /* it says what others say: left out */
            else a[i * n + j] = s / a[j * n + j];
        }
    for (int i = 0; i < n; i++) { for (int q = 0; q < i; q++) x[i] -= a[i * n + q] * x[q]; x[i] /= a[i * n + i]; }
    for (int i = n - 1; i >= 0; i--) { for (int q = i + 1; q < n; q++) x[i] -= a[q * n + i] * x[q]; x[i] /= a[i * n + i]; }
}

static bool attempt(Knot *k, Tie *tie, int n, int turns, bool light)
{
    int vars = k->bodies * 4, m = n * 2;
    double *w = mem_alloc((size_t)vars * sizeof *w), *j = mem_alloc((size_t)(m * vars) * sizeof *j), *a = mem_alloc((size_t)(m * m) * sizeof *a), *e = mem_alloc((size_t)m * sizeof *e);
    double best = 1e300;
    int stuck = 0;
    bool good = false;
    for (int i = 0; i < k->bodies; i++) {
        Body *b = &k->body[i];
        b->bends = b->guide >= 0 && (b->joined || turns > 1);
        for (int q = 0; q < 4; q++) { b->move[q] = 0; w[i * 4 + q] = ease(k, b, q, turns, light); }
    }
    for (int s = 0; s < STEPS; s++) {
        double now = worst(k, tie, n);
        if (now < GOOD) { good = true; if (now < 1e-9 || s > STEPS / 2) break; }
        if (now > best * .9 && ++stuck > 6) break;
        best = fmin(best, now);
        m = 0;
        memset(j, 0, (size_t)(n * 2 * vars) * sizeof *j);
        for (int i = 0; i < n; i++) {
            Tie *t = &tie[i];
            Geo ga = moved(k, &t->r->a, t->a), gb = moved(k, &t->r->b, t->b);
            t->flat = hypot(ga.x - gb.x, ga.y - gb.y) < 1e-3;
            int got = look(k, t, e + m);
            const int who[2] = { t->a, t->b == t->a ? -1 : t->b };
            for (int q = 0; q < 2; q++) for (int v = 0; who[q] >= 0 && v < 4; v++) {
                int at = who[q] * 4 + v;
                double up[2], down[2], *x = &k->body[who[q]].move[v], keep = *x;
                if (!w[at]) continue;
                *x = keep + 1e-3; look(k, t, up);
                *x = keep - 1e-3; look(k, t, down);
                *x = keep;
                for (int o = 0; o < got; o++) j[(m + o) * vars + at] = (up[o] - down[o]) / 2e-3;
            }
            m += got;
        }
        for (int r = 0; r < m; r++) for (int q = 0; q <= r; q++) {
            double sum = 0;
            for (int v = 0; v < vars; v++) if (w[v]) sum += j[r * vars + v] * w[v] * j[q * vars + v];
            a[r * m + q] = a[q * m + r] = sum;
        }
        solve(a, e, m);
        for (int v = 0; v < vars; v++) {
            double sum = 0;
            if (w[v]) for (int r = 0; r < m; r++) sum += j[r * vars + v] * e[r];
            if (w[v] && isfinite(sum)) k->body[v / 4].move[v % 4] -= sum * w[v];
        }
    }
    mem_free(w); mem_free(j); mem_free(a); mem_free(e);
    for (int i = 0; i < k->bodies; i++) if (k->body[i].bends) {         /* it cannot be nothing */
        double v[4];
        both_ends(k, &k->body[i], v);
        good &= hypot(v[2] - v[0], v[3] - v[1]) >= .01;
    }
    return good && worst(k, tie, n) < GOOD;
}

/* What was moved keeps its form, and all that is tied to it, with sides as long as each other,
   goes the same way: a regular shape does not have to be made again. */
static bool together(Knot *k, const Tie *tie, int n)
{
    double dx = 0, dy = 0;
    bool regular = false, any = false;
    for (int i = 0; i < n; i++) regular |= tie[i].r->kind == REL_EQUAL;
    for (int i = 0; regular && i < k->bodies; i++) {
        const Body *b = &k->body[i];
        if (!b->held || b->kind != END_GUIDE) continue;
        int now = canvas_find_guide(k->c, b->id), was = canvas_find_guide(k->was, b->id);
        if (any || now < 0 || was < 0) return false;
        const Guide *g = &k->c->guide.v[now], *o = &k->was->guide.v[was];
        if (g->shape != o->shape || g->angle != o->angle || g->length != o->length || g->radius != o->radius || g->curve != o->curve) return false;
        dx = (g->x - o->x) * k->aspect;
        dy = o->y - g->y;
        any = true;
    }
    if (!any) return false;
    for (int i = 0; i < k->bodies; i++) {
        Body *b = &k->body[i];
        bool stays = b->fixed || b->held;
        b->bends = false;
        b->move[0] = stays ? 0 : dx;
        b->move[1] = stays ? 0 : dy;
        b->move[2] = b->move[3] = 0;
    }
    return worst(k, tie, n) < GOOD;
}

/* ---- all together ---- */

static void affine_of(const Body *b, double aspect, double m[6])
{
    /* y goes down in the canvas, and columns have their own width */
    double t = b->move[2] / LEVER, co = cos(t), si = sin(t), x = b->x, y = b->y;
    double dx = x + b->move[0] - co * x + si * y, dy = y + b->move[1] - si * x - co * y;
    if (!t) { dx = b->move[0]; dy = b->move[1]; }
    m[0] = co; m[1] = si / aspect; m[2] = dx / aspect;
    m[3] = -si * aspect; m[4] = co; m[5] = -dy;
}

void relations_carry(Canvas *c, const bool *which, const double m[6], double aspect)
{
    for (int i = 0; i < c->guide.n; i++) {
        int l = c->guide.v[i].layer ? canvas_find_layer(c, c->guide.v[i].layer) : -1;
        if (l >= 0 && which[l]) guide_move(&c->guide.v[i], m, aspect);
    }
    for (int i = 0; i < c->relation.n; i++) for (int q = 0; q < 2; q++) {
        End *e = q ? &c->relation.v[i].b : &c->relation.v[i].a;
        int l = e->kind == END_LAYER ? canvas_find_layer(c, e->id) : -1;
        if (l < 0 || !which[l]) continue;
        double x = e->x, y = e->y, dx = cos(e->angle * RAD) / aspect, dy = -sin(e->angle * RAD);
        if (e->part > SPOT_LEFT && (m[1] || m[3] || m[0] != 1 || m[4] != 1)) e->angle = atan2(-(m[3] * dx + m[4] * dy), (m[0] * dx + m[1] * dy) * aspect) / RAD;
        e->x = m[0] * x + m[1] * y + m[2];
        e->y = m[3] * x + m[4] * y + m[5];
    }
}

static double tidy(double v) { return floor(v * 1e6 + .5) / 1e6; }

static void write_down(Canvas *c, const Knot *k, LayerMoves *moves)
{
    for (int i = 0; i < k->bodies; i++) {
        const Body *b = &k->body[i];
        if (b->bends) {
            double v[4];
            Guide *g = &c->guide.v[b->guide];
            if (fabs(b->move[0]) + fabs(b->move[1]) + fabs(b->move[2]) + fabs(b->move[3]) < 1e-6) continue;
            both_ends(k, b, v);
            Guide to = guide_between(1, v[0], -v[1], v[2], -v[3]);
            if (fabs(b->move[0]) + fabs(b->move[1]) > 1e-6) { g->x = floor(v[0] / k->aspect * 1e7 + .5) / 1e7; g->y = floor(-v[1] * 1e7 + .5) / 1e7; }
            g->angle = floor(to.angle * 1e9 + .5) / 1e9;
            g->length = floor(to.length * 1e7 + .5) / 1e7;
            guide_tidy(g);
            continue;
        }
        bool turns = fabs(b->move[2]) > 1e-7;
        if (!turns && fabs(b->move[0]) < 1e-5 && fabs(b->move[1]) < 1e-5) continue;
        LayerMove mv = { .layer = b->id, .turns = turns };
        Body own = *b;
        if (!turns) own.move[2] = 0;
        affine_of(&own, k->aspect, mv.m);
        if (!turns) { mv.m[2] = tidy(mv.m[2]); mv.m[5] = tidy(mv.m[5]); }
        if (b->kind == END_GUIDE) {
            Guide *g = &c->guide.v[canvas_find_guide(c, b->id)];
            guide_move(g, mv.m, k->aspect);
            g->x = tidy(g->x); g->y = tidy(g->y); g->angle = floor(g->angle * 1e9 + .5) / 1e9;
            continue;
        }
        bool *which = mem_alloc((size_t)c->layer.n);
        for (int q = 0; q < c->layer.n; q++) which[q] = relation_root(c, c->layer.v[q].id) == b->id;
        relations_carry(c, which, mv.m, k->aspect);
        mem_free(which);
        vec_push(moves, mv);
    }
}

/* without: a relation that is not looked at, or 0. pin: one more, that lasts only now, or NULL. */
static bool fit(const Canvas *c, const Canvas *was, double aspect, const End *held, int n, const Relation *pin, u32 without, Knot *k)
{
    Tie *tie = mem_alloc((size_t)(c->relation.n + 1) * sizeof *tie);
    int ties = 0, used = 0;
    *k = (Knot){ .c = c, .was = was, .aspect = aspect, .body = mem_alloc((size_t)(c->relation.n * 2 + 2) * sizeof(Body)), .turned = mem_alloc((size_t)(c->guide.n + 1) * sizeof(double)) };
    for (int i = 0; i < c->guide.n; i++) {
        const Guide *g = &c->guide.v[i];
        int w = canvas_find_guide(was, g->id);
        if (w < 0 || g->shape != GUIDE_LINE || was->guide.v[w].shape != GUIDE_LINE) continue;
        double before = was->guide.v[w].angle;
        while (g->angle + k->turned[i] - before > 90) k->turned[i] -= 180;
        while (g->angle + k->turned[i] - before < -90) k->turned[i] += 180;
    }
    for (int i = 0; i < c->relation.n; i++) {
        const Relation *r = &c->relation.v[i];
        if (r->id == without || relation_sizes(r) || !makes_sense(r, end_geo(c, aspect, &r->a), end_geo(c, aspect, &r->b))) continue;
        Relation before = *r;
        bool known = false;
        for (int q = 0; q < was->relation.n; q++) if (was->relation.v[q].id == r->id) { before = was->relation.v[q]; known = true; }
        /* on which side it was: the points of layers of a new one are where they are now */
        const Canvas *see = known ? was : c;
        Geo a = end_geo(see, aspect, &before.a), b = end_geo(see, aspect, &before.b);
        double d = a.kind && b.kind && (r->kind == REL_DISTANCE || r->kind == REL_TANGENT) ? distance(r, &a, &b, false) : 1;
        add_body(k, &r->a);
        add_body(k, &r->b);
        tie[ties++] = (Tie){ r, d < -1e-6 ? -1 : 1, body_of(k, &r->a), body_of(k, &r->b), false };
    }
    if (pin) {
        add_body(k, &pin->a);
        tie[ties++] = (Tie){ pin, 1, body_of(k, &pin->a), -1, false };
    }
    for (int i = 0; i < ties; i++) for (int q = 0; q < 2 && tie[i].r->kind == REL_JOIN; q++) {
        int b = q ? tie[i].b : tie[i].a;
        if (b >= 0 && (q ? &tie[i].r->b : &tie[i].r->a)->part) k->body[b].joined = true;
    }
    for (int i = 0; i < n; i++) { int b = body_of(k, &held[i]); if (b >= 0) k->body[b].held = true; }
    /* only what is tied to something that is not true has to move */
    bool *in_ = mem_alloc((size_t)k->bodies + 1), more = true;
    for (int i = 0; i < ties; i++) {
        double e[2];
        int got = look(k, &tie[i], e);
        for (int q = 0; q < got; q++) if (!(fabs(e[q]) < GOOD)) { if (tie[i].a >= 0) in_[tie[i].a] = true; if (tie[i].b >= 0) in_[tie[i].b] = true; if (tie[i].a < 0 && tie[i].b < 0) more = false; }
    }
    bool possible = more;
    while (more) {
        more = false;
        for (int i = 0; i < ties; i++) {
            int a = tie[i].a, b = tie[i].b;
            if (a < 0 || b < 0 || in_[a] == in_[b]) continue;
            in_[a] = in_[b] = more = true;
        }
    }
    for (int i = 0; i < ties; i++) {
        int b = tie[i].a >= 0 ? tie[i].a : tie[i].b;
        if (b >= 0 && in_[b]) tie[used++] = tie[i];
    }
    for (int i = 0; i < k->bodies; i++) if (!in_[i]) k->body[i].fixed = true;
    bool done = possible && (!used || together(k, tie, used));
    for (int p = 0; possible && !done && p < 8; p++) done = attempt(k, tie, used, p % 4, p > 3);
    mem_free(in_);
    mem_free(tie);
    return done;
}

static void leave(Knot *k) { mem_free(k->body); mem_free(k->turned); }

/* ---- layers that are as big as somebody said ---- */

/* How a layer has to be stretched for that to be true, around its first place: along the side
   that is measured, or all of it when what is measured goes across. */
static bool stretch_of(const Relation *r, double aspect, double k, double m[9])
{
    int a = r->a.part - 1, b = r->b.part - 1;
    double x = (r->b.x - r->a.x) * aspect, y = r->b.y - r->a.y, d = hypot(x, y), s = k - 1;
    if (!(d > .01) || !isfinite(k) || !(k > 1e-4) || k > 1e4) return false;
    x /= d;
    y /= d;
    bool side = a / 3 == b / 3 || a % 3 == b % 3;
    memset(m, 0, 9 * sizeof *m);
    m[0] = side ? 1 + s * x * x : k;
    m[4] = side ? 1 + s * y * y : k;
    m[1] = side ? s * x * y / aspect : 0;
    m[3] = side ? s * x * y * aspect : 0;
    m[2] = r->a.x - m[0] * r->a.x - m[1] * r->a.y;
    m[5] = r->a.y - m[3] * r->a.x - m[4] * r->a.y;
    return true;
}

static bool layer_goes(const Canvas *c, u32 root)
{
    const Layer *l = &c->layer.v[canvas_find_layer(c, root)];
    return !layer_still(l) && !(l->live.of && l->live.axis);
}

static bool stretch(Canvas *c, double aspect, u32 without, LayerMoves *moves)
{
    bool *which = NULL, good = false, fail = false;
    for (int turn = 0; turn < 24 && !good && !fail; turn++) {   /* one across another changes it a little */
        good = true;
        for (int i = 0; i < c->relation.n && !fail; i++) {
            const Relation *r = &c->relation.v[i];
            LayerMove mv = { .turns = true };
            double now;
            if (r->id == without || !relation_sizes(r) || r->kind != REL_DISTANCE || !relation_measure(c, aspect, r, &now) || fabs(now - r->value) < 1e-4) continue;
            mv.layer = relation_root(c, r->a.id);
            if (r->value < .5 || !mv.layer || !layer_goes(c, mv.layer) || !stretch_of(r, aspect, r->value / now, mv.m)) { fail = true; break; }
            if (!which) which = mem_alloc((size_t)c->layer.n);
            for (int q = 0; q < c->layer.n; q++) which[q] = relation_root(c, c->layer.v[q].id) == mv.layer;
            relations_carry(c, which, mv.m, aspect);
            vec_push(moves, mv);
            good = false;
        }
    }
    mem_free(which);
    return good && !fail;
}

/* What stretching changes besides the layers, to leave it as it was. */
typedef struct { Relation *r; Guide *g; bool any; } Before;

static Before keep(const Canvas *c)
{
    Before b = { 0 };
    for (int i = 0; i < c->relation.n; i++) b.any |= relation_sizes(&c->relation.v[i]);
    if (!b.any) return b;
    b.r = mem_alloc((size_t)c->relation.n * sizeof *b.r);
    memcpy(b.r, c->relation.v, (size_t)c->relation.n * sizeof *b.r);
    b.g = mem_alloc((size_t)(c->guide.n + 1) * sizeof *b.g);
    for (int i = 0; i < c->guide.n; i++) { b.g[i] = c->guide.v[i]; guide_hold(&b.g[i]); }
    return b;
}

static void back(Canvas *c, Before *b, bool again)
{
    if (!b->any) return;
    if (again) memcpy(c->relation.v, b->r, (size_t)c->relation.n * sizeof *b->r);
    for (int i = 0; i < c->guide.n; i++) {
        if (again) { Guide g = c->guide.v[i]; c->guide.v[i] = b->g[i]; b->g[i] = g; }
        guide_leave(&b->g[i]);
    }
    mem_free(b->r);
    mem_free(b->g);
}

bool relations_solve(Canvas *c, const Canvas *was, double aspect, const End *held, int n, const End *pin, LayerMoves *moves)
{
    Knot k;
    Relation at = { .kind = REL_JOIN };
    if (pin) {
        at.a = at.b = *pin;
        at.b.kind = END_KINDS;
    }
    Before before = keep(c);
    int moved_ = moves->n;
    if (before.any && !stretch(c, aspect, 0, moves)) { back(c, &before, true); moves->n = moved_; return false; }
    bool done = fit(c, was, aspect, held, n, pin ? &at : NULL, 0, &k);
    if (!done && pin) {                 /* as near as it can go one way or the other */
        double best = 1e300;
        for (int i = ALONG_X; i <= ALONG_Y; i++) {
            Knot one;
            at.along = (Along)i;
            bool good = fit(c, was, aspect, held, n, &at, 0, &one);
            Geo now = good ? moved(&one, &at.a, body_of(&one, &at.a)) : (Geo){ 0 };
            double off = hypot(now.x - at.b.x * aspect, now.y + at.b.y);
            bool better = good && off < best;
            if (better) { leave(&k); k = one; best = off; done = true; } else leave(&one);
        }
    }
    if (done) write_down(c, &k, moves); else moves->n = moved_;
    back(c, &before, !done);
    leave(&k);
    return done;
}

int relations_against(Canvas *c, const Canvas *was, double aspect, u32 id, u32 *out, int most)
{
    int n = 0;
    for (int i = 0; i < c->relation.n && n < most; i++) {
        Knot k;
        if (c->relation.v[i].id == id) continue;
        LayerMoves moves = { 0 };
        Before before = keep(c);
        if (!before.any || stretch(c, aspect, c->relation.v[i].id, &moves)) {
            if (fit(c, was, aspect, NULL, 0, NULL, c->relation.v[i].id, &k)) out[n++] = c->relation.v[i].id;
            leave(&k);
        }
        back(c, &before, true);
        vec_free(&moves);
    }
    return n;
}

void relations_measure(Canvas *c, double aspect)
{
    for (int i = 0; i < c->relation.n; i++) {
        double v;
        if (relation_measure(c, aspect, &c->relation.v[i], &v) && fabs(v - c->relation.v[i].value) > 2e-6) c->relation.v[i].value = v;
    }
}
