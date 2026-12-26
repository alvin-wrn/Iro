#include "script/host.h"
#include "color/modes.h"
#include "doc/compose.h"
#include "doc/part.h"
#include "doc/rig.h"
#include "doc/shade.h"
#include "doc/shape.h"
#include "doc/transform.h"
#include "files/export.h"
#include "media/media.h"
#include "platform/win.h"
#include "script/brushes.h"

static const char *const makers[] = { "Layer", "Shape", "Text", "Image", "Guide", "Arc", "Curve", "Line", "Rectangle", "Polygon", "Group", "Canvas", "command" };

bool make_is(const char *name)
{
    for (int i = 0; i < COUNT(makers); i++) if (!strcmp(makers[i], name)) return true;
    return false;
}

const char *make_verbs(int kind)
{
    switch (kind) {
    case T_CANVAS: return " select relate param forget pixel export turn resize flatten delete copy ";
    case T_LAYER: return " delete copy merge clear rasterize bake move rotate scale flip mask paint erase fill effect white mirror untouch say_as letter wear skew distort silhouette outline split export ";
    case T_LETTER: return " delete split circle ";
    case T_GUIDE: case T_EFFECT: case T_RELATION: case T_NODE: return " delete ";
    case T_GROUP: return " delete ungroup export ";
    default: return "";
    }
}

/* ---- what is given ---- */

/* The rest of what is said when something is made are its properties. */
static bool dress_up(Script *s, Value made, const Value *arg, int n)
{
    for (int i = 0; i < n; i++) {
        if (!arg[i].label) continue;
        Value v = arg[i];
        v.label = NULL;
        if (!script_set(s, made.as.thing, arg[i].label, v)) return false;
    }
    return true;
}

static bool numbers(Script *s, const Value *arg, int n, const char *what, double *v)
{
    for (int i = 0; i < n; i++) if (!script_number(s, &arg[i], what, &v[i])) return false;
    return true;
}

static bool option(Script *s, const Value *arg, int n, const char *label, double *v)
{
    const Value *a = script_labelled(arg, n, label);
    return !a || script_number(s, a, label, v);
}

/* No label but these, that are separated by spaces. */
static bool only(Script *s, const Value *arg, int n, const char *labels)
{
    char w[40];
    for (int i = 0; i < n; i++) {
        if (!arg[i].label) continue;
        snprintf(w, sizeof w, " %s ", arg[i].label);
        if (!strstr(labels, w)) return script_fail(s, "script.property", arg[i].label);
    }
    return true;
}

static const Canvas *here(void) { return run_project()->canvas.v[run_project()->active]; }
static Value layer_now(void) { return v_thing(T_LAYER, canvas_layer(here())->id, 0); }

/* ---- making ---- */

static bool make_layer(Script *s, const Value *arg, int n, int plain, Value *out)
{
    const char *name = NULL;
    if (plain > 1 || (plain && !script_text(s, arg, "Layer", &name))) return false;
    if (!host_edit(s, (Edit){ .kind = EDIT_LAYER_ADD, .canvas = here()->id, .text = "Layer" }, true)) return false;
    *out = layer_now();
    if (name && *name) {
        Value v = arg[0];
        if (!script_set(s, out->as.thing, "name", v)) return false;
    }
    return dress_up(s, *out, arg, n);
}

static bool make_text(Script *s, const Value *arg, int n, int plain, Value *out)
{
    const char *text;
    const Canvas *c = here();
    double k = run_project()->aspect;
    if (plain != 1 || !script_text(s, arg, "Text", &text)) return false;
    if (!*text) text = " ";
    Origin o = { .kind = ORIGIN_TEXT, .family = "Segoe UI", .style = "Regular", .size = 64, .color = 0xFF000000u, .m = { 1 / k, 0, c->w / 2., 0, 1, c->h / 2. } };
    u32 id = doc_new_id();
    if (!host_edit(s, (Edit){ .kind = EDIT_LAYER_ORIGIN, .canvas = c->id, .layer = id, .a = 1, .origin = origin_new(&o, text) }, true)) return false;
    *out = v_thing(T_LAYER, id, 0);
    if (arg[0].live && !script_set(s, out->as.thing, "text", arg[0])) return false;
    /* where it is, once it is as big as it is going to be */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < n; i++) if (arg[i].label) {
            Value v = arg[i];
            bool place = !strcmp(v.label, "x") || !strcmp(v.label, "y");
            v.label = NULL;
            if (place == (pass == 1) && !script_set(s, out->as.thing, arg[i].label, v)) return false;
        }
    return true;
}

/* Shape("M0 0L..."), or a whole SVG; or the name of one and its numbers, in pixels of the canvas. */
static bool make_shape(Script *s, const Value *arg, int n, int plain, Value *out)
{
    static const struct { const char *name; int least, most; } kinds[] = { { "rectangle", 4, 4 }, { "ellipse", 4, 4 }, { "star", 3, 5 }, { "polygon", 3, 4 }, { "line", 4, 4 } };
    const char *what;
    double k = run_project()->aspect, v[5] = { 0, 0, 0, 5, .45 };
    int i = 0;
    Form *f = NULL;
    if (plain < 1 || !script_text(s, arg, "Shape", &what)) return false;
    while (i < COUNT(kinds) && strcmp(kinds[i].name, what)) i++;
    if (i < COUNT(kinds)) {
        if (plain - 1 < kinds[i].least || plain - 1 > kinds[i].most || !numbers(s, arg + 1, plain - 1, what, v)) return false;
        double x = v[0] * k, y = v[1];
        bool round_ = i == 2 || i == 3;
        if (round_ ? !(v[2] > 0 && v[3] >= 3 && v[3] <= 1e4 && v[4] > 0 && v[4] <= 1) : i < 2 && !(v[2] > 0 && v[3] > 0)) return script_fail(s, "script.arguments", what);
        f = i == 0 ? shape_box(x, y, x + v[2] * k, y + v[3]) : i == 1 ? shape_ellipse(x, y, x + v[2] * k, y + v[3]) : i == 4 ? shape_line(x, y, v[2] * k, v[3]) : shape_star(x, y, v[2], (int)v[3], i == 3 ? 1 : v[4], 0);
    } else if (plain == 1) f = form_read_as(what, true);
    if (!f) return script_fail(s, "script.arguments", "Shape");
    Origin o = { .kind = ORIGIN_SHAPE, .color = i == 4 ? 0 : 0xFF000000u, .ink = 0xFF000000u, .line = i == 4 ? 1 : 0, .m = { 1 / k, 0, 0, 0, 1, 0 } };
    u32 id = doc_new_id();
    Edit e = { .kind = EDIT_LAYER_ORIGIN, .canvas = here()->id, .layer = id, .a = 1, .origin = shape_origin(&o, f, i < COUNT(kinds) ? what : "shape") };
    form_free(f);
    if (!host_edit(s, e, true)) return false;
    *out = v_thing(T_LAYER, id, 0);
    if (i == COUNT(kinds) && arg[0].live && !script_set(s, out->as.thing, "path", arg[0])) return false;
    for (int pass = 0; pass < 2; pass++) for (int q = 0; q < n; q++) if (arg[q].label) {        /* where it is, once it is as big as it is going to be */
        Value w = arg[q];
        bool place = !strcmp(w.label, "x") || !strcmp(w.label, "y") || !strcmp(w.label, "width") || !strcmp(w.label, "height");
        w.label = NULL;
        if (place == (pass == 1) && !script_set(s, out->as.thing, arg[q].label, w)) return false;
    }
    return true;
}

static bool make_image(Script *s, const Value *arg, int n, int plain, Value *out)
{
    const char *path, *why;
    const Canvas *c = here();
    Origin o = { .kind = ORIGIN_IMAGE };
    double dpi, aspect = run_project()->aspect;
    if (plain != 1 || !script_text(s, arg, "Image", &path)) return false;
    if (!placed_load(path, &o.w, &o.h, &dpi, &why)) return script_fail(s, why, path);
    double k = fmin(1, fmin(c->w * aspect / o.w, (double)c->h / o.h));
    o.m[0] = k / aspect;
    o.m[4] = k;
    o.m[2] = floor((c->w - o.w * o.m[0]) / 2 + .5);
    o.m[5] = floor((c->h - o.h * k) / 2 + .5);
    u32 id = doc_new_id();
    Edit e = { .kind = EDIT_LAYER_ORIGIN, .canvas = c->id, .layer = id, .a = 1, .origin = origin_new(&o, NULL) };
    e.store = placed_draw(path, e.origin, c->tw, c->th);
    str_copy(e.path, sizeof e.path, path);
    placed_forget();
    if (!host_edit(s, e, true)) return false;
    *out = v_thing(T_LAYER, id, 0);
    return (!arg[0].live || script_set(s, out->as.thing, "path", arg[0])) && dress_up(s, *out, arg, n);
}

static bool make_guide(Script *s, const char *what, const Value *arg, int n, int plain, Value *out)
{
    const Canvas *c = here();
    Guide g = guide_line(c->w / 2., c->h / 2., 90);
    const char *name = NULL;
    double v[5] = { 0, 0, 0, 0, 360 };
    if (*what == 'G') {
        double length = 0;              /* before its angle: only one with ends goes all around */
        if (plain > 1 || (plain && !script_text(s, arg, what, &name)) || !option(s, arg, n, "length", &length)) return false;
        g.length = length > 0 ? length : 0;
    } else if (*what == 'L') {
        if (plain != 4 || !numbers(s, arg, plain, what, v)) return false;
        g = guide_between(run_project()->aspect, v[0], v[1], v[2], v[3]);
    }
    else if (*what == 'A') {
        if (plain < 3 || plain > 5 || !numbers(s, arg, plain, what, v)) return false;
        g = (Guide){ .shape = GUIDE_ARC, .x = v[0], .y = v[1], .radius = v[2], .angle = v[3], .sweep = v[4] };
    } else {
        double (*pt)[3], (*own)[2];
        int count;
        if (plain != 1 || !points_of(s, arg, 2, &pt, &count)) return false;
        own = arena_alloc(script_arena(s), (size_t)count * sizeof *own);
        for (int i = 0; i < count; i++) { own[i][0] = pt[i][0]; own[i][1] = pt[i][1]; }
        g = (Guide){ .shape = GUIDE_CURVE, .x = own[0][0], .y = own[0][1], .curve = curve_new(CURVE_THROUGH, false, own, count) };
        if (!g.curve) return script_fail(s, "script.need.points", "");
    }
    if (!guide_tidy(&g)) { guide_leave(&g); return script_fail(s, "script.arguments", what); }
    g.id = doc_new_id();
    if (!host_edit(s, (Edit){ .kind = EDIT_GUIDE_PUT, .canvas = c->id, .a = -1, .guide = g }, false)) return false;
    *out = v_thing(T_GUIDE, g.id, 0);
    if (name && *name && !script_set(s, out->as.thing, "name", arg[0])) return false;
    if (*what == 'A') {                 /* its numbers may follow something */
        static const char *const props[] = { "x", "y", "radius", "angle", "sweep" };
        for (int i = 0; i < plain; i++) if (arg[i].live && !script_set(s, out->as.thing, props[i], arg[i])) return false;
    }
    if (*what == 'L') {
        static const char *const props[] = { "x", "y", "x2", "y2" };
        for (int i = 0; i < plain; i++) if (arg[i].live && !script_set(s, out->as.thing, props[i], arg[i])) return false;
    }
    if (*what == 'C' && !script_set(s, out->as.thing, "points", arg[0])) return false;
    return dress_up(s, *out, arg, n);
}

/* Rectangle(x, y, width, height) and Polygon(x, y, radius, sides): the group that has their guides. */
static bool make_rig(Script *s, const char *what, const Value *arg, int n, int plain, Value *out)
{
    double v[4];
    Rig rig = { 0 };
    const Project *p = run_project();
    if (plain != 4 || !numbers(s, arg, plain, what, v)) return false;
    bool made = *what == 'R' ? rig_rectangle(&rig, p, what, v[0], v[1], v[0] + v[2], v[1] + v[3], true) : rig_polygon(&rig, p, what, v[0], v[1], v[0], v[1] - v[2], (int)fmin(1e6, fmax(0, v[3])));
    if (!made) return script_fail(s, "script.arguments", what);
    const u32 canvas = here()->id;
    int before = here()->group.n;
    bool ok = true;
    for (int i = 0; i < rig.n; i++) { rig.v[i].canvas = canvas; if (ok) ok = host_edit(s, rig.v[i], false); else mem_free(rig.v[i].ids); }
    vec_free(&rig);
    if (!ok) return false;
    *out = v_thing(T_GROUP, here()->group.v[before].id, 0);
    return dress_up(s, *out, arg, n);
}

static bool make_group(Script *s, const Value *arg, int n, int plain, Value *out)
{
    const char *name;
    if (plain < 1 || plain > 2 || !script_text(s, arg, "Group", &name)) return false;
    int count = 0;
    u32 *ids = NULL;
    if (plain == 2) {
        if (arg[1].kind != V_LIST) return script_fail(s, "script.not.list", "");
        count = arg[1].as.list->n;
        for (int i = 0; i < count; i++) if (arg[1].as.list->v[i].kind != V_THING) return script_fail(s, "script.need.thing", "Group");
        ids = mem_alloc((size_t)(count + 1) * sizeof *ids);
        for (int i = 0; i < count; i++) ids[i] = arg[1].as.list->v[i].as.thing.id;
    }
    Edit e = { .kind = EDIT_GROUP_ADD, .canvas = here()->id, .ids = ids, .nids = count };
    str_copy(e.text, sizeof e.text, *name ? name : "Group");
    int before = here()->group.n;
    if (!host_edit(s, e, false)) return false;
    if (here()->group.n == before) return script_fail(s, "script.need.thing", "Group");
    *out = v_thing(T_GROUP, here()->group.v[before].id, 0);
    return dress_up(s, *out, arg, n);
}

static bool make_canvas(Script *s, const Value *arg, int n, int plain, Value *out)
{
    const char *name;
    double v[2];
    if (plain != 3 || !script_text(s, arg, "Canvas", &name) || !numbers(s, arg + 1, 2, "Canvas", v)) return false;
    if (!(v[0] >= 1 && v[1] >= 1 && v[0] <= CANVAS_MOST && v[1] <= CANVAS_MOST)) return script_fail(s, "script.arguments", "Canvas");
    Canvas *c = canvas_make(name, (int)v[0], (int)v[1], 0xFFFFFFFFu, "Layer 1");
    *out = v_thing(T_CANVAS, c->id, 0);
    return host_edit(s, (Edit){ .kind = EDIT_CANVAS_ADD, .made = c }, false) && dress_up(s, *out, arg, n);
}

/* ---- on the canvas ---- */

static bool on_select(Script *s, const Canvas *c, const Value *arg, int n, int plain)
{
    static const char *const kinds[] = { "all", "none", "invert", "rect", "ellipse", "lasso", "wand", "layer", "grow", "feather", "move" };
    static const char *const ways[WAYS] = { "new", "add", "take", "cross" };
    static const int takes[] = { 0, 0, 0, 4, 4, 1, 3, 0, 1, 1, 2 };
    Selection w = { .touching = true };
    const Value *way = script_labelled(arg, n, "way"), *all = script_labelled(arg, n, "every_layer"), *touching = script_labelled(arg, n, "touching");
    double v[4] = { 0 }, (*pt)[3];
    int k, count;
    if (!plain || !only(s, arg, n, " way feather every_layer touching ") || (k = which_of(s, arg, kinds, COUNT(kinds), "select")) < 0 || plain != takes[k] + 1) return false;
    if (way) { int q = which_of(s, way, ways, WAYS, "way"); if (q < 0) return false; w.way = (SelectWay)q; }
    if (!option(s, arg, n, "feather", &w.feather)) return false;
    if (all) w.all = v_true(all);
    if (touching) w.touching = v_true(touching);
    w.kind = (SelectKind)k;
    if (w.kind == SELECT_LASSO) {
        if (!points_of(s, &arg[1], 3, &pt, &count)) return false;
        for (int i = 0; i < count; i++) vec_push(&w.pt, ((Pt){ (float)pt[i][0], (float)pt[i][1] }));
    } else if (!numbers(s, arg + 1, plain - 1, "select", v)) return false;
    memcpy(w.box, v, sizeof w.box);
    if (k == 3 || k == 4) { w.box[2] += v[0]; w.box[3] += v[1]; }
    if (w.kind == SELECT_WAND) w.by = v[2];
    if (w.kind == SELECT_GROW || w.kind == SELECT_FEATHER) w.by = v[0];
    Selection *own = mem_alloc(sizeof *own);
    *own = w;
    return host_edit(s, (Edit){ .kind = EDIT_SELECT, .canvas = c->id, .select = own }, false);
}

/* part: the point or the line of it, or NULL. */
static bool end_of(Script *s, const Value *v, const Value *part, End *e)
{
    double n = 0;
    const char *word = part && part->kind == V_TEXT ? part->as.s : NULL;
    if (part && !word && !script_number(s, part, "relate", &n)) return false;
    if (v->kind == V_TEXT) {
        for (int i = 0; i < SPOTS; i++) if (!strcmp(v->as.s, spot_ids[i])) { *e = (End){ .kind = i ? END_CANVAS : END_ORIGIN, .part = i }; return true; }
        return script_fail(s, "script.one.of", v->as.s);
    }
    if (v->kind != V_THING || (v->as.thing.kind != T_GUIDE && v->as.thing.kind != T_LAYER)) return script_fail(s, "script.need.thing", "relate");
    e->kind = v->as.thing.kind == T_GUIDE ? END_GUIDE : END_LAYER;
    e->id = v->as.thing.id;
    if (!part) return true;
    if (e->kind == END_LAYER) {
        int spot = word || !(n >= 0 && n < SPOTS) ? SPOTS : (int)n;
        for (int i = 0; word && i < SPOTS; i++) if (!strcmp(word, i ? spot_ids[i] : "top left")) spot = i;
        e->part = 1 + spot;
        return spot < SPOTS || script_fail(s, "script.one.of", word ? word : "relate");
    }
    if (!word) { e->part = KEY_POINT + imax(0, (int)n); return true; }
    for (int i = 1; i < KEYS; i++) if (!strcmp(word, key_ids[i])) e->part = i;
    return e->part || script_fail(s, "script.one.of", word);
}

static bool on_relate(Script *s, const Canvas *c, const Value *arg, int n, int plain, Value *out)
{
    static const char *const alongs[ALONG_KINDS] = { "line", "x", "y" };
    const Value *along = script_labelled(arg, n, "along"), *in_ = script_labelled(arg, n, "inside");
    Relation r = { .value = NAN };
    int k;
    if (plain < 3 || plain > 4 || !only(s, arg, n, " along inside from to ") || (k = which_of(s, arg, relation_ids, REL_KINDS, "relate")) < 0) return false;
    r.kind = (RelationKind)k;
    if (!end_of(s, &arg[1], script_labelled(arg, n, "from"), &r.a) || !end_of(s, &arg[2], script_labelled(arg, n, "to"), &r.b) || (plain == 4 && !script_number(s, &arg[3], "relate", &r.value))) return false;
    if (along) { if ((k = which_of(s, along, alongs, ALONG_KINDS, "along")) < 0) return false; r.along = (Along)k; }
    if (in_) r.inside = v_true(in_);

    const u32 id = c->id;
    if (!host_edit(s, (Edit){ .kind = EDIT_RELATION_ADD, .canvas = id, .relation = r, .b = 4, .c = 4 }, false)) return false;
    Spot o;
    if (!host_find(run_project(), id, &o)) return false;
    *out = v_thing(T_RELATION, o.c->relation.v[o.c->relation.n - 1].id, 0);
    return plain < 4 || !arg[3].live || script_set(s, out->as.thing, "value", arg[3]);
}

/* doc.export(path): all of it, or with `only` some layers and groups; layer.export(path): that one, on nothing. */
static bool on_export(Script *s, const Spot *o, const Value *arg, int n, int plain)
{
    const Value *which = script_labelled(arg, n, "only"), *cut = script_labelled(arg, n, "trim");
    bool part = which || o->kind != T_CANVAS, trim = cut ? v_true(cut) : o->kind != T_CANVAS;
    int canvas = o->canvas, ids = 0;
    u32 own = o->kind == T_LAYER ? o->l->id : o->kind == T_GROUP ? o->group->id : 0, *id = &own;
    if (which && o->kind != T_CANVAS) return script_fail(s, "script.property", "only");
    if (own) ids = 1;
    if (which) {
        const Value *v = which->kind == V_LIST ? which->as.list->v : which;
        int many = which->kind == V_LIST ? which->as.list->n : 1;
        id = arena_alloc(script_arena(s), (size_t)(many + 1) * sizeof *id);
        for (; ids < many; ids++) {
            Spot in_;
            if (v[ids].kind != V_THING || (v[ids].as.thing.kind != T_LAYER && v[ids].as.thing.kind != T_GROUP)) return script_fail(s, "script.need.thing", "only");
            if (!host_spot(s, v[ids].as.thing, &in_)) return false;
            if (in_.canvas != canvas) return script_fail(s, "script.need.thing", "only");
            id[ids] = v[ids].as.thing.id;
        }
    }
    const Project *p = o->p;
    const char *path, *dot;
    double quality = 92;
    const Value *alpha = script_labelled(arg, n, "alpha");
    int f = 0;
    if (plain != 1 || !only(s, arg, n, " quality alpha only trim ") || !script_text(s, arg, "export", &path) || !option(s, arg, n, "quality", &quality)) return false;
    dot = strrchr(path, '.');
    while (f < FORMAT_COUNT && (!dot || _stricmp(dot + 1, format_ids[f]))) f++;
    if (f == FORMAT_COUNT && dot && !_stricmp(dot + 1, "jpeg")) f = FORMAT_JPEG;
    if (f == FORMAT_COUNT) return script_fail(s, "script.format", path);
    if (!host_settle(s)) return false;
    run_dress();
    p = run_project();
    ExportOptions w = { .format = (Format)f, .color = export_best((Format)f, p->mode, p->print), .quality = iclamp((int)quality, 1, 100), .alpha = !alpha || v_true(alpha), .profile = true };
    Project *frozen = project_freeze(p);
    const char *why = !frozen ? "script.format" : part && !export_only(frozen, canvas, id, ids) ? "export.error.empty" : NULL;
    if (!why && trim && !export_trim(frozen, canvas, w.box)) why = "export.error.empty";
    if (!why) why = export_canvas(frozen, canvas, &w, path);
    project_free(frozen);
    return !why || script_fail(s, why, path);
}

static bool on_canvas(Script *s, const Spot *o, const char *f, const Value *arg, int n, Value *out)
{
    const Canvas *c = o->c;
    int plain = script_plain(arg, n);
    const char *t;
    double v[4] = { 0 };
    static const char *const turns[] = { "flip_x", "flip_y", "right", "left", "half" };
    if (!strcmp(f, "select")) return on_select(s, c, arg, n, plain);
    if (!strcmp(f, "relate")) return on_relate(s, c, arg, n, plain, out);
    if (!strcmp(f, "export")) return on_export(s, o, arg, n, plain);
    if (!only(s, arg, n, "")) return false;
    if (!strcmp(f, "param")) return n == 2 && script_text(s, arg, f, &t) && script_keep(s, t, arg[1]);
    if (!strcmp(f, "forget")) return n == 1 && script_text(s, arg, f, &t) && script_forget(s, t);
    if (!strcmp(f, "pixel")) {
        u32 px, id = c->id;
        if (n != 2 || !numbers(s, arg, 2, f, v)) return false;
        run_dress();
        Spot now;
        if (host_find(run_project(), id, &now) && compose_pick(now.c, (int)floor(v[0]), (int)floor(v[1]), &px) && px >> 24) *out = v_color(px & 0xFFFFFF);
        return true;
    }
    if (!strcmp(f, "turn")) {
        int k = n == 1 ? which_of(s, arg, turns, COUNT(turns), f) : -1;
        return k >= 0 && host_edit(s, (Edit){ .kind = EDIT_CANVAS_TURN, .canvas = c->id, .a = k }, false);
    }
    if (!strcmp(f, "resize")) {         /* and where the old corner goes */
        if ((n != 2 && n != 4) || !numbers(s, arg, n, f, v)) return false;
        for (int i = 0; i < 4; i++) v[i] = floor(fmin(1e6, fmax(-1e6, v[i])) + .5);
        return host_edit(s, (Edit){ .kind = EDIT_CANVAS_SIZE, .canvas = c->id, .a = (int)v[0], .b = (int)v[1], .c = (int)v[2], .d = (int)v[3] }, false);
    }
    if (!strcmp(f, "flatten")) return !n && host_edit(s, (Edit){ .kind = EDIT_LAYER_FLATTEN, .canvas = c->id }, true);
    if (!strcmp(f, "delete")) return !n && host_edit(s, (Edit){ .kind = EDIT_CANVAS_DELETE, .canvas = c->id }, false);
    if (n || !host_edit(s, (Edit){ .kind = EDIT_CANVAS_COPY, .canvas = c->id, .text = " copy" }, false)) return false;
    *out = v_thing(T_CANVAS, here()->id, 0);
    return true;
}

/* ---- on a layer ---- */

typedef struct { u32 color; int opacity; bool keep; } Pour;

static void pour(u32 *px, int stride, int x, int y, int w, int h, void *user)
{
    const Pour *p = user;
    (void)x; (void)y;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        u32 b = px[j * stride + i], a = p->keep ? b >> 24 : 255, o = 0, k = (u32)p->opacity;
        for (int sh = 0; sh < 32; sh += 8) {
            u32 c = sh == 24 ? a : ((p->color >> sh & 255) * a + 127) / 255;
            o |= ((b >> sh & 255) * (255 - k) + c * k + 127) / 255 << sh;
        }
        px[j * stride + i] = o;
    }
}

static bool on_paint(Script *s, const Layer *l, bool erase, const Value *arg, int n, int plain)
{
    double (*pt)[3];
    const Value *color = script_labelled(arg, n, "color"), *closed = script_labelled(arg, n, "closed");
    Brush b = { .erase = erase };
    BrushSet hold;
    int count;
    const char *why;
    b.color = 0xFF000000u;
    if (plain != 1 || !only(s, arg, n, BRUSH_LABELS "color closed ") || !points_of(s, arg, 1, &pt, &count)) return false;
    if (color && !is_color(s, color, "color", &b.color)) return false;
    if (!brush_read(s, arg, n, &b, &hold)) { brush_leave(&hold); return false; }
    bool around = closed && v_true(closed);
    float (*own)[3] = arena_alloc(script_arena(s), (size_t)(count + 1) * sizeof *own);
    for (int i = 0; i < count + around; i++) for (int q = 0; q < 3; q++) own[i][q] = (float)pt[i % count][q];
    bool ok = run_stroke(l->id, &b, (const float (*)[3])own, count + around, &why);
    brush_leave(&hold);
    script_touch(s);
    host_of(s)->dirty = true;
    return ok || script_fail(s, why, "");
}

static bool on_fill(Script *s, const Layer *l, const Value *arg, int n, int plain)
{
    double opacity = 100;
    Pour p = { .keep = l->keep_alpha };
    const char *why;
    if (plain != 1 || !only(s, arg, n, " opacity ") || !is_color(s, arg, "fill", &p.color) || !option(s, arg, n, "opacity", &opacity)) return false;
    p.opacity = (int)(fmin(100, fmax(0, opacity)) * 2.55 + .5);
    bool ok = run_filter(l->id, pour, &p, &why);
    script_touch(s);
    host_of(s)->dirty = true;
    return ok || script_fail(s, why, "");
}

static bool on_effect(Script *s, const Spot *o, const Value *arg, int n, int plain, Value *out)
{
    const char *ids[FX_KINDS];
    for (int i = 0; i < FX_KINDS; i++) ids[i] = fx_info[i].id;
    int k = plain == 1 ? which_of(s, arg, ids, FX_KINDS, "effect") : -1;
    if (k < 0) return false;
    if (o->l->fx && o->l->fx->n == FX_MOST) return script_fail(s, "script.effects.full", "");
    Effects *e = effects_new(o->l->fx);
    u32 id = doc_new_id();
    e->v[e->n] = fx_usual((FxKind)k);
    e->v[e->n++].id = id;
    if (!host_edit(s, (Edit){ .kind = EDIT_LAYER_EFFECTS, .canvas = o->c->id, .layer = o->l->id, .fx = e }, false)) return false;
    *out = v_thing(T_EFFECT, id, 0);
    return dress_up(s, *out, arg, n);
}

/* ---- letters drawn by hand ---- */

/* The byte where the letter in that place begins; less than 0 are from the end. -1: there is none. */
static int letter_byte(const char *text, double at)
{
    int n = 0;
    for (const char *t = text; *t; n++) utf8_next(&t);
    if (at < 0) at += n;
    if (!(at >= 0 && at < n) || at != floor(at)) return -1;
    const char *t = text;
    for (int i = (int)at; i > 0; i--) utf8_next(&t);
    return (int)(t - text);
}

static bool on_letter_new(Script *s, const Spot *o, const Value *arg, int n, int plain, Value *out)
{
    const char *t;
    if (plain != 1 || !script_text(s, arg, "letter", &t)) return false;
    u32 cp = *t ? utf8_next(&t) : 0, id = doc_new_id();
    if (!cp || *t) return script_fail(s, "script.arguments", "letter");
    if (!host_edit(s, (Edit){ .kind = EDIT_LETTER_NEW, .canvas = o->c->id, .layer = o->l->id, .a = (int)cp, .b = 2, .node = id }, true)) return false;
    Spot now;
    if (!host_find(run_project(), id, &now)) return script_fail(s, "script.no.font", "");
    *out = v_thing(T_LETTER, id, 0);
    return dress_up(s, *out, arg, n);
}

static bool on_wear(Script *s, const Spot *o, const Value *arg, int n)
{
    const Value *w = &arg[1];
    const char *text = o->l->origin->text ? o->l->origin->text : "";
    if (n != 2) return false;
    if (w->kind != V_NONE && (w->kind != V_THING || w->as.thing.kind != T_LETTER)) return script_fail(s, "script.need.thing", "wear");
    const Form *f = w->kind == V_THING ? origin_variant(o->l->origin, w->as.thing.id) : NULL;
    if (w->kind == V_THING && !f) return script_fail(s, "script.need.thing", "wear");
    double many = arg->kind == V_LIST ? arg->as.list->n : arg->kind == V_RANGE ? range_count(arg) : 1;
    if (!(many <= (double)strlen(text))) return script_fail(s, "script.index", "wear");
    u32 *ids = mem_alloc((size_t)(many + 1) * sizeof *ids);
    for (int i = 0; i < (int)many; i++) {
        double at;
        char what[32];
        if (arg->kind == V_RANGE) at = range_at(arg, i);
        else if (!script_number(s, arg->kind == V_LIST ? &arg->as.list->v[i] : arg, "wear", &at)) { mem_free(ids); return false; }
        int b = letter_byte(text, at);
        const char *c = text + imax(b, 0);
        snprintf(what, sizeof what, "%g", at);
        if (b < 0 || (f && utf8_next(&c) != f->cp)) { mem_free(ids); return script_fail(s, b < 0 ? "script.index" : "script.arguments", what); }
        ids[i] = (u32)b;
    }
    return host_edit(s, (Edit){ .kind = EDIT_LETTER_PICK, .canvas = o->c->id, .layer = o->l->id, .node = f ? f->id : 0, .ids = ids, .nids = (int)many }, true);
}

static bool on_letter(Script *s, const Spot *o, const char *f, const Value *arg, int n)
{
    Edit e = { .kind = EDIT_LETTER_PUT, .canvas = o->c->id, .layer = o->l->id };
    double v[3];
    if (script_plain(arg, n) != n || n > 3 || !numbers(s, arg, n, f, v)) return false;
    if (!strcmp(f, "delete") && !n) { e.kind = EDIT_LETTER_DELETE; e.node = o->form->id; return host_edit(s, e, true); }
    if (!strcmp(f, "split") && n == 2) {
        if (!(v[0] >= 0 && v[0] < o->form->nodes && v[1] > 0 && v[1] < 1)) return script_fail(s, "script.arguments", f);
        e.form = form_new(o->form);
        form_split(e.form, (int)v[0], v[1]);
        return host_edit(s, e, true);
    }
    if (!strcmp(f, "circle") && n == 3 && v[2] > 0 && v[2] < 50) {
        e.form = form_new(o->form);
        form_add_circle(e.form, v[0], v[1], v[2]);
        return host_edit(s, e, true);
    }
    return false;
}

/* skew(right, down): how many degrees its sides lean; distort([[x, y], ...]): where its corners go, around it from the upper left one. */
static bool on_bend(Script *s, const Spot *o, bool skew, const Value *arg, int n)
{
    const Layer *l = o->l;
    double v[2] = { 0 }, (*pt)[3], to[4][2];
    int box[4], count;
    Affine a;
    if (script_plain(arg, n) != n || n < 1 || n > (skew ? 2 : 1)) return false;
    if (skew ? !numbers(s, arg, n, "skew", v) : !points_of(s, arg, 4, &pt, &count)) return false;
    if (!skew && count != 4) return script_fail(s, "script.need.points", "distort");
    if (skew && (fabs(v[0]) > 89 || fabs(v[1]) > 89)) return script_fail(s, "script.arguments", "skew");
    Store *part = o->c->selected && !l->origin && !l->live.of ? part_take(l->store, o->c->selected, false) : NULL;
    bool any = store_bounds(part ? part : l->store, box);
    store_free(part);
    if (!any) return true;              /* an empty one is nowhere */
    double x = (box[0] + box[2]) / 2., y = (box[1] + box[3]) / 2., k = run_project()->aspect, r = tan(v[0] * IRO_PI / 180) / k, d = tan(v[1] * IRO_PI / 180) * k;
    for (int i = 0; i < 4 && !skew; i++) { int q = i ^ (i >> 1); to[q][0] = pt[i][0]; to[q][1] = pt[i][1]; }
    if (skew) a = (Affine){ { 1, -r, r * y, d, 1, -d * x } };
    else if (!affine_corners(box, to, &a)) return script_fail(s, "script.arguments", "distort");
    Edit e = { .kind = EDIT_LAYER_SCALE, .canvas = o->c->id, .layer = l->id, .b = 1, .c = 1 };
    memcpy(e.m, a.m, sizeof e.m);
    return host_edit(s, e, false);
}

/* Its silhouette as the matrix of a brush, by rows: silhouette(), silhouette(columns) or silhouette(columns, rows). */
static bool on_silhouette(Script *s, const Spot *o, const Value *arg, int n, Value *out)
{
    double v[2] = { 0 };
    Shade shade;
    int columns, rows;
    if (n > 2 || !numbers(s, arg, n, "silhouette", v)) return false;
    for (int i = 0; i < n; i++) if (!(v[i] >= 1 && v[i] <= NIB_MOST)) return script_fail(s, "script.arguments", "silhouette");
    const u32 id = o->l->id;
    Spot now;
    run_dress();
    if (!host_find(run_project(), id, &now)) return false;
    *out = v_list(script_arena(s));
    if (!shade_take(now.c, now.l, run_project()->aspect, &shade)) { shade_free(&shade); return true; }
    shade_points(&shade, &columns, &rows);
    if (n) rows = n > 1 ? (int)v[1] : iclamp((int)(v[0] * (shade.box[3] - shade.box[1]) / ((shade.box[2] - shade.box[0]) * shade.aspect) + .5), 1, NIB_MOST);
    if (n) columns = (int)v[0];
    Nib *nib = shade_nib(&shade, columns, rows);
    for (int y = 0; y < nib->h; y++) {
        Value row = v_list(script_arena(s));
        for (int x = 0; x < nib->w; x++) v_push(&row, v_number(nib->at[y * nib->w + x] / 255.));
        v_push(out, row);
    }
    nib_free(nib);
    shade_free(&shade);
    return true;
}

/* The same as the "d" of an SVG path, with curves: outline() or outline(tolerance), in thousandths of its longest side. */
static bool on_outline(Script *s, const Spot *o, const Value *arg, int n, Value *out)
{
    double v[1] = { 0 };
    Shade shade;
    if (n > 1 || !numbers(s, arg, n, "outline", v)) return false;
    if (n && !(v[0] > 0 && v[0] <= 100)) return script_fail(s, "script.arguments", "outline");
    const u32 id = o->l->id;
    Spot now;
    StrBuf d = { 0 };
    run_dress();
    if (!host_find(run_project(), id, &now)) return false;
    if (shade_take(now.c, now.l, run_project()->aspect, &shade)) {
        Nib *nib = shade_curved(&shade, n ? v[0] / 1000 * imax(shade.w, shade.h) : SHADE_NEAR);
        form_write(nib->form, &d);
        nib_free(nib);
    }
    shade_free(&shade);
    *out = v_text(script_arena(s), d.n ? d.s : "");
    sb_free(&d);
    return true;
}

static bool on_layer(Script *s, const Spot *o, const char *f, const Value *arg, int n, Value *out)
{
    const Layer *l = o->l;
    int plain = script_plain(arg, n), k;
    double v[4] = { 0 };
    Edit e = { .canvas = o->c->id, .layer = l->id };
    if (!strcmp(f, "paint") || !strcmp(f, "erase")) return on_paint(s, l, *f == 'e', arg, n, plain);
    if (!strcmp(f, "fill")) return on_fill(s, l, arg, n, plain);
    if (!strcmp(f, "effect")) return on_effect(s, o, arg, n, plain, out);
    if (!strcmp(f, "letter") || !strcmp(f, "wear")) {
        if (!l->origin || l->origin->kind != ORIGIN_TEXT) return script_fail(s, "script.need.thing", f);
        return *f == 'l' ? on_letter_new(s, o, arg, n, plain, out) : on_wear(s, o, arg, n);
    }
    if (!strcmp(f, "copy") || !strcmp(f, "mirror")) {
        const char *name = NULL;
        bool live = *f == 'm';
        if (plain > 1 || (plain && !live && !script_text(s, arg, f, &name))) return false;
        e.kind = live ? EDIT_LAYER_LIVE : EDIT_LAYER_COPY;
        str_copy(e.text, sizeof e.text, live ? " mirror" : " copy");
        if (live) {
            if (plain && (arg->kind != V_THING || arg->as.thing.kind != T_GUIDE)) return script_fail(s, "script.need.thing", f);
            e.live = (Live){ .axis = plain ? arg->as.thing.id : 0, .flip = true, .size = 1 };
            e.b = !plain;
        }
        u32 canvas = o->c->id;
        Spot now;
        if (!host_edit(s, e, true) || !host_find(run_project(), canvas, &now)) return false;
        *out = v_thing(T_LAYER, canvas_layer(now.c)->id, 0);
        return (!name || script_set(s, out->as.thing, "name", arg[0])) && dress_up(s, *out, arg, n);
    }
    if (!only(s, arg, n, "")) return false;
    if (!strcmp(f, "skew") || !strcmp(f, "distort")) return on_bend(s, o, *f == 's', arg, n);
    if (!strcmp(f, "silhouette")) return on_silhouette(s, o, arg, n, out);
    if (!strcmp(f, "outline")) return on_outline(s, o, arg, n, out);
    if (!strcmp(f, "split")) {
        double at[2];
        const Form *was = origin_drawn(o->l->origin);
        if (!was || n != 2 || !numbers(s, arg, n, f, at)) return false;
        if (!(at[0] >= 0 && at[0] < was->nodes && at[1] > 0 && at[1] < 1)) return script_fail(s, "script.arguments", f);
        Form *more = form_new(was);
        form_split(more, (int)at[0], at[1]);
        return host_edit(s, (Edit){ .kind = EDIT_LETTER_PUT, .canvas = o->c->id, .layer = o->l->id, .form = more }, true);
    }
    if (!strcmp(f, "mask")) {
        static const char *const ways[] = { "remove", "show", "hide", "invert", "apply" };
        if ((k = n == 1 ? which_of(s, arg, ways, COUNT(ways), f) : -1) < 0) return false;
        e.kind = k == 4 ? EDIT_LAYER_MASK_BAKE : EDIT_LAYER_MASK;
        e.a = k;
        return host_edit(s, e, false);
    }
    if (!strcmp(f, "say_as")) {
        if (n != 1 || (arg->kind != V_NONE && (arg->kind != V_THING || arg->as.thing.kind != T_LAYER))) return script_fail(s, "script.need.thing", f);
        e.kind = EDIT_LAYER_TWIN;
        e.a = arg->kind == V_THING ? (int)arg->as.thing.id : 0;
        return host_edit(s, e, true);
    }
    if (!strcmp(f, "flip")) {
        static const char *const ways[] = { "x", "y", "right", "left", "half" };
        if ((k = n == 1 ? which_of(s, arg, ways, COUNT(ways), f) : -1) < 0) return false;
        e.kind = EDIT_LAYER_TURN;
        e.a = k;
        return host_edit(s, e, false);
    }
    bool takes = !strcmp(f, "move") || !strcmp(f, "rotate") || !strcmp(f, "scale") || !strcmp(f, "white");
    if (takes && (n > 3 || !numbers(s, arg, n, f, v))) return false;
    if (!strcmp(f, "move")) { e.kind = EDIT_LAYER_SHIFT; e.a = (int)floor(fmin(1e7, fmax(-1e7, v[0])) + .5); e.b = (int)floor(fmin(1e7, fmax(-1e7, v[1])) + .5); return n == 2 && host_edit(s, e, false); }
    if (!strcmp(f, "rotate") || !strcmp(f, "scale")) {
        bool turn = *f == 'r';
        e.kind = EDIT_LAYER_SCALE;
        e.b = 1;
        e.m[0] = turn ? v[0] : 0;
        e.m[1] = turn ? 1 : v[0];
        e.m[2] = turn ? 1 : n > 1 ? v[1] : v[0];
        if (n < 1 || n > (turn ? 1 : 2) || !e.m[1] || !e.m[2]) return false;
        return host_edit(s, e, false);
    }
    if (!strcmp(f, "white")) { e.kind = EDIT_LAYER_WHITE; e.a = (int)v[0]; e.b = (int)v[1]; e.c = n == 0 ? 0 : n == 3 ? imax(1, (int)v[2]) : 2; return (n == 0 || n >= 2) && host_edit(s, e, false); }
    if (n) return false;
    static const struct { const char *f; EditKind kind; } plainly[] = { { "delete", EDIT_LAYER_DELETE }, { "merge", EDIT_LAYER_MERGE }, { "clear", EDIT_LAYER_CLEAR }, { "rasterize", EDIT_LAYER_RASTER }, { "bake", EDIT_LAYER_BAKE }, { "untouch", EDIT_LAYER_UNTOUCH } };
    for (int i = 0; i < COUNT(plainly); i++) if (!strcmp(f, plainly[i].f)) {
        e.kind = plainly[i].kind;
        if (e.kind == EDIT_LAYER_DELETE && o->c->layer.n < 2) return script_fail(s, "layer.last", "");
        return host_edit(s, e, false);
    }
    return false;
}

/* ---- all of them ---- */

static bool on_thing(Script *s, const Spot *o, const char *f, const Value *arg, int n, Value *out)
{
    if (o->kind == T_CANVAS) return on_canvas(s, o, f, arg, n, out);
    if (o->kind == T_LAYER && !strcmp(f, "export")) return on_export(s, o, arg, n, script_plain(arg, n));
    if (o->kind == T_LAYER) return on_layer(s, o, f, arg, n, out);
    if (o->kind == T_LETTER) return on_letter(s, o, f, arg, n);
    if (!strcmp(f, "export")) return on_export(s, o, arg, n, script_plain(arg, n));
    if (n) return false;
    if (o->kind == T_EFFECT) {
        Effects *e = effects_new(o->l->fx);
        memmove(e->v + o->at, e->v + o->at + 1, (size_t)(e->n - 1 - o->at) * sizeof *e->v);
        if (!--e->n) { effects_free(e); e = NULL; }
        return host_edit(s, (Edit){ .kind = EDIT_LAYER_EFFECTS, .canvas = o->c->id, .layer = o->l->id, .fx = e }, false);
    }
    if (o->kind == T_NODE) {
        u8 *gone = mem_alloc((size_t)o->form->nodes);
        gone[o->at] = 1;
        Form *left = form_new(o->form);
        form_drop(left, gone);
        mem_free(gone);
        if (!left->loops && o->form == origin_drawn(o->l->origin) && o->l->origin->kind == ORIGIN_TEXT) {      /* its text goes nowhere now */
            form_free(left);
            return host_edit(s, (Edit){ .kind = EDIT_LAYER_ORIGIN, .canvas = o->c->id, .layer = o->l->id, .a = 1, .origin = origin_railed(o->l->origin, TEXT_FREE, NULL) }, true);
        }
        if (!left->loops && origin_shape(o->l->origin)) { form_free(left); return host_edit(s, (Edit){ .kind = EDIT_LAYER_DELETE, .canvas = o->c->id, .layer = o->l->id }, true); }
        return host_edit(s, (Edit){ .kind = EDIT_LETTER_PUT, .canvas = o->c->id, .layer = o->l->id, .form = left }, true);
    }
    if (o->kind == T_RELATION) return host_edit(s, (Edit){ .kind = EDIT_RELATION_DELETE, .canvas = o->c->id, .a = (int)o->r->id }, false);
    u32 id = o->kind == T_GUIDE ? o->g->id : o->group->id;
    return host_edit(s, (Edit){ .kind = !strcmp(f, "ungroup") ? EDIT_GROUP_BREAK : EDIT_NODE_DELETE, .canvas = o->c->id, .node = id }, false);
}

bool make_call(Script *s, const Thing *on, const char *f, const Value *arg, int n, Value *out)
{
    int plain = script_plain(arg, n);
    Spot o;
    if (on) return host_first(s, 0, "") && host_spot(s, *on, &o) && on_thing(s, &o, f, arg, n, out);
    if (!strcmp(f, "command")) {
        const char *id;
        if (n != 1 || !script_text(s, arg, f, &id)) return false;
        vec_push(&host_of(s)->after, mem_strdup(id));
        return true;
    }
    if (!run_project()) return script_fail(s, "script.no.project", "");
    if (!strcmp(f, "Layer")) return make_layer(s, arg, n, plain, out);
    if (!strcmp(f, "Shape")) return make_shape(s, arg, n, plain, out);
    if (!strcmp(f, "Text")) return make_text(s, arg, n, plain, out);
    if (!strcmp(f, "Image")) return make_image(s, arg, n, plain, out);
    if (!strcmp(f, "Rectangle") || !strcmp(f, "Polygon")) return make_rig(s, f, arg, n, plain, out);
    if (!strcmp(f, "Group")) return make_group(s, arg, n, plain, out);
    if (!strcmp(f, "Canvas")) return make_canvas(s, arg, n, plain, out);
    return make_guide(s, f, arg, n, plain, out);
}
