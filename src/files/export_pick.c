/* Exporting some layers or groups, and not all of a canvas. */
#include "doc/dress.h"
#include "files/export.h"

bool export_only(Project *p, int canvas, const u32 *id, int n)
{
    Canvas *c = project_edit(p, canvas);
    typedef struct { bool on, veiled; } State;
    State *is = mem_alloc((size_t)(c->tree.n + 1) * sizeof *is);
    bool any = false;
    c->paper = 0;
    for (int i = 0; i < c->tree.n; i++) {               /* each one comes after what it is in */
        const Nested *t = &c->tree.v[i];
        int up = t->up ? i - 1 : -1, k;
        bool asked = false;
        while (up >= 0 && c->tree.v[up].id != t->up) up--;
        for (int q = 0; q < n && !asked; q++) asked = id[q] == t->id;
        /* what is asked for is seen, though it was hidden; what is hidden inside of it is not */
        if (asked) is[i] = (State){ true, false };
        else if (up >= 0) is[i] = is[up];
        if (t->kind == NEST_GROUP && !asked && (k = canvas_find_group(c, t->id)) >= 0) is[i].veiled |= c->group.v[k].hidden;
        if (t->kind != NEST_LAYER || (k = canvas_find_layer(c, t->id)) < 0) continue;
        Layer *l = &c->layer.v[k];
        l->hidden = !is[i].on || is[i].veiled || (l->hidden && !asked);
        l->veiled = false;
        if (l->hidden || !l->opacity) continue;
        layer_dress(c, l);
        any = true;
    }
    mem_free(is);
    return any;
}

bool export_trim(const Project *p, int canvas, int box[4])
{
    const Canvas *c = p->canvas.v[canvas];
    bool any = false;
    for (int i = 0; i < c->layer.n; i++) {
        const Layer *l = &c->layer.v[i];
        const Cover *mask = layer_mask(l);
        if (layer_unseen(l) || !l->opacity) continue;
        for (const Store *s = layer_seen(l); s; s = s->under) {
            int b[4], m[4];
            if (!store_bounds(s, b)) continue;
            if (mask && !mask->outside) {
                if (!cover_bounds(mask, m)) continue;
                for (int k = 0; k < 4; k++) b[k] = k < 2 ? imax(b[k], m[k]) : imin(b[k], m[k]);
            }
            b[0] = imax(b[0], 0); b[1] = imax(b[1], 0); b[2] = imin(b[2], c->w); b[3] = imin(b[3], c->h);
            if (b[0] >= b[2] || b[1] >= b[3]) continue;
            for (int k = 0; k < 4; k++) box[k] = !any ? b[k] : k < 2 ? imin(box[k], b[k]) : imax(box[k], b[k]);
            any = true;
        }
    }
    return any;
}
