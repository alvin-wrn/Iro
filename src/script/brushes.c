#include "script/brushes.h"
#include "doc/pieces.h"
#include "doc/tip.h"

static bool number(Script *s, const Value *arg, int n, const char *label, double lo, double hi, double *v)
{
    const Value *a = script_labelled(arg, n, label);
    if (!a) return true;
    if (!script_number(s, a, label, v)) return false;
    *v = *v >= lo ? fmin(*v, hi) : lo;
    return true;
}

/* A name; the "d" of an SVG path, or a whole SVG; or its rows: texts, where a blank or a dot paints nothing, a figure that many
   tenths and any other letter all; or lists of numbers from 0 to 1. */
static bool shape(Script *s, const Value *v, Nib **out)
{
    if (v->kind == V_TEXT) {
        for (int i = 0; i < NIB_SHAPES; i++) if (!strcmp(v->as.s, nib_shape_id(i))) { *out = nib_ready(i); return true; }
        if (strchr("Mm<", v->as.s[0]) && v->as.s[0]) {
            Form *f = form_read(v->as.s);
            if (!f) return script_fail(s, "script.arguments", "shape");
            pieces_arrange(f);
            *out = nib_curved(f, NULL);
            return true;
        }
        return script_fail(s, "script.one.of", v->as.s);
    }
    if (v->kind != V_LIST) return script_fail(s, "script.not.list", "shape");
    const ValueList *rows = v->as.list;
    int w = 0;
    for (int i = 0; i < rows->n; i++) {
        const Value *r = &rows->v[i];
        if (r->kind != V_TEXT && r->kind != V_LIST) return script_fail(s, "script.not.list", "shape");
        w = imax(w, r->kind == V_TEXT ? (int)strlen(r->as.s) : r->as.list->n);
    }
    if (!w || w > NIB_MOST || rows->n > NIB_MOST) return script_fail(s, "script.arguments", "shape");
    *out = nib_new(w, rows->n);
    for (int y = 0; y < rows->n; y++) {
        const Value *r = &rows->v[y];
        u8 *to = (*out)->at + y * w;
        if (r->kind == V_TEXT) {
            for (int x = 0; r->as.s[x]; x++) {
                char c = r->as.s[x];
                to[x] = c == ' ' || c == '.' ? 0 : c >= '0' && c <= '9' ? (u8)((c - '0') * 25.5 + .5) : 255;
            }
        } else for (int x = 0; x < r->as.list->n; x++) {
            double k;
            if (!script_number(s, &r->as.list->v[x], "shape", &k)) return false;
            to[x] = (u8)(fmin(1, fmax(0, k)) * 255 + .5);
        }
    }
    nib_settle(*out);
    return true;
}

/* A number, that is always so; or [[pixels, value], ...]: the last one is the end of the cycle. */
static bool change(Script *s, const Value *v, int kind, Sway *to)
{
    double a[2], k;
    *to = sway_usual(kind);
    if (v->kind != V_LIST) {
        if (!script_number(s, v, sway_ids[kind], &k)) return false;
        to->at[0][1] = to->at[1][1] = (float)k;
        return true;
    }
    const ValueList *l = v->as.list;
    float at[SWAY_POINTS][2];
    if (l->n < 2 || l->n > SWAY_POINTS) return script_fail(s, "script.need.points", sway_ids[kind]);
    for (int i = 0; i < l->n; i++) {
        if (l->v[i].kind != V_LIST || l->v[i].as.list->n != 2) return script_fail(s, "script.need.points", sway_ids[kind]);
        for (int q = 0; q < 2; q++) if (!script_number(s, &l->v[i].as.list->v[q], sway_ids[kind], &a[q])) return false;
        at[i][0] = (float)a[0];
        at[i][1] = (float)a[1];
        if (i ? at[i][0] <= at[i - 1][0] : at[i][0] != 0) return script_fail(s, "script.arguments", sway_ids[kind]);
    }
    to->cycle = at[l->n - 1][0];
    to->at[0][1] = at[0][1];
    to->at[1][1] = at[l->n - 1][1];
    for (int i = 1; i + 1 < l->n; i++) if (sway_add(to, at[i][0] / to->cycle, at[i][1]) < 0) return script_fail(s, "script.arguments", sway_ids[kind]);
    return true;
}

bool brush_read(Script *s, const Value *arg, int n, Brush *b, BrushSet *hold)
{
    double size = 20, hardness = 80, opacity = 100, flow = 100, spacing = 10, radius, start = 0;
    const Value *kept = script_labelled(arg, n, "brush"), *tip = script_labelled(arg, n, "tip"), *drawn = script_labelled(arg, n, "shape");
    const char *name;
    *hold = brush_usual(false);
    brush_leave(hold);
    b->by_size = true;
    if (kept) {
        if (!script_text(s, kept, "brush", &name)) return false;
        if (!book_find(name, hold)) return script_fail(s, "script.no.name", name);
        size = hold->size * 2;
        opacity = hold->opacity;
        flow = hold->flow;
        spacing = hold->spacing;
        b->by_size = hold->by_size;
        b->by_flow = hold->by_flow;
    }
    if (!number(s, arg, n, "size", .5, 2 * BRUSH_MOST, &size)) return false;
    radius = size / 2;
    if (!number(s, arg, n, "radius", .25, BRUSH_MOST, &radius) || !number(s, arg, n, "hardness", 0, 100, &hardness) || !number(s, arg, n, "opacity", 0, 100, &opacity)
        || !number(s, arg, n, "flow", 0, 100, &flow) || !number(s, arg, n, "spacing", 1, 1000, &spacing) || !number(s, arg, n, "start", 0, 1e9, &start)) return false;
    if (tip) {
        int k = 0;
        if (!script_text(s, tip, "tip", &name)) return false;
        while (k < TIP_SHAPES && strcmp(name, tip_ids[k])) k++;
        if (k == TIP_SHAPES) return script_fail(s, "script.one.of", name);
        b->tip = tip_like((TipShape)k);
        brush_leave(hold);              /* it is round again */
    }
    if (drawn) {
        brush_leave(hold);
        if (!shape(s, drawn, &hold->nib)) return false;
    }
    bool changes = false;
    for (int i = 0; i < SWAYS; i++) {
        const Value *v = script_labelled(arg, n, sway_ids[i]);
        if (v && !change(s, v, i, &hold->sway[i])) return false;
        changes |= v != NULL;
    }
    if (changes && !hold->nib) hold->nib = nib_ready(tip ? (int)tip_which(&b->tip) : hardness >= 95 ? TIP_HARD : hardness >= 50 ? TIP_MEDIUM : TIP_SOFT);
    b->size = (float)radius * 2;
    b->hardness = (float)hardness / 100;
    b->opacity = (float)opacity / 100;
    b->flow = (float)flow / 100;
    b->spacing = (float)spacing / 100;
    b->way = start;                     /* where in what changes along it the stroke begins */
    b->nib = hold->nib;
    b->sway = b->nib ? brush_sway(hold) : NULL;
    return true;
}
