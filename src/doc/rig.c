#include "doc/rig.h"

static u32 guide(Rig *o, Guide g)
{
    g.id = doc_new_id();
    vec_push(o, ((Edit){ .kind = EDIT_GUIDE_PUT, .a = -1, .guide = g }));
    return g.id;
}

static End end(u32 id, int part) { return (End){ .kind = END_GUIDE, .id = id, .part = part }; }

static void tie(Rig *o, RelationKind kind, End a, End b)
{
    vec_push(o, ((Edit){ .kind = EDIT_RELATION_ADD, .relation = { .id = doc_new_id(), .kind = kind, .a = a, .b = b, .value = NAN } }));
}

static void group(Rig *o, const char *name, const u32 *id, int n)
{
    Edit e = { .kind = EDIT_GROUP_ADD, .ids = mem_alloc((size_t)n * sizeof *id), .nids = n };
    memcpy(e.ids, id, (size_t)n * sizeof *id);
    snprintf(e.text, sizeof e.text, "%s", name);
    vec_push(o, e);
}

u32 rig_line(Rig *o, Guide g, bool fixed)
{
    u32 id = guide(o, g);
    if (fixed) tie(o, REL_DISTANCE, end(id, KEY_START), end(id, KEY_END));
    return id;
}

bool rig_rectangle(Rig *o, const Project *p, const char *name, double x0, double y0, double x1, double y1, bool middle)
{
    double l = fmin(x0, x1), r = fmax(x0, x1), t = fmin(y0, y1), b = fmax(y0, y1), a = p->aspect;
    if ((r - l) * a < 1 || b - t < 1) return false;
    const u32 id[5] = { guide(o, guide_between(a, l, t, r, t)), guide(o, guide_between(a, r, t, r, b)), guide(o, guide_between(a, r, b, l, b)), guide(o, guide_between(a, l, b, l, t)),
                        middle ? guide(o, guide_between(a, l, t, r, b)) : 0 };
    group(o, name, id, middle ? 5 : 4);
    for (int i = 0; i < 4; i++) tie(o, REL_JOIN, end(id[i], KEY_END), end(id[(i + 1) % 4], KEY_START));
    tie(o, REL_PARALLEL, (End){ .kind = END_CANVAS, .part = SPOT_TOP }, end(id[0], 0));
    tie(o, REL_PARALLEL, end(id[0], 0), end(id[2], 0));
    tie(o, REL_SQUARE, end(id[0], 0), end(id[1], 0));
    tie(o, REL_SQUARE, end(id[0], 0), end(id[3], 0));
    if (middle) {
        tie(o, REL_JOIN, end(id[0], KEY_START), end(id[4], KEY_START));
        tie(o, REL_JOIN, end(id[1], KEY_END), end(id[4], KEY_END));
    }
    return true;
}

bool rig_polygon(Rig *o, const Project *p, const char *name, double cx, double cy, double x, double y, int sides)
{
    double a = p->aspect, r = hypot((x - cx) * a, y - cy), from = guide_angle_to(cx, cy, a, x, y), px, py, nx, ny;
    u32 id[RIG_SIDES + 1];
    if (sides < 3 || sides > RIG_SIDES || r < 1) return false;
    const Guide circle = { .shape = GUIDE_ARC, .x = cx, .y = cy, .radius = r, .sweep = 360 };
    id[sides] = guide(o, circle);
    for (int i = 0; i < sides; i++) {
        guide_point(&circle, a, from + 360. * i / sides, &px, &py);
        guide_point(&circle, a, from + 360. * (i + 1) / sides, &nx, &ny);
        id[i] = guide(o, guide_between(a, px, py, nx, ny));
    }
    group(o, name, id, sides + 1);
    for (int i = 0; i < sides; i++) tie(o, REL_JOIN, end(id[i], KEY_END), end(id[(i + 1) % sides], KEY_START));
    for (int i = 0; i < sides; i++) tie(o, REL_JOIN, end(id[sides], 0), end(id[i], KEY_START));
    for (int i = 1; i < sides; i++) tie(o, REL_EQUAL, end(id[0], 0), end(id[i], 0));
    return true;
}

void rig_do(Rig *o)
{
    const u32 gesture = 0x80000000u | doc_new_id();
    for (int i = 0; i < o->n; i++) { o->v[i].gesture = gesture; edit_do(o->v[i]); }
    vec_free(o);
}
